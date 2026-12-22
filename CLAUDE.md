# VibePlates Development Notes (a fork of GPlates)

## Project Overview
VibePlates is an AI-built, agent-ready fork of GPlates, the open-source plate tectonics
reconstruction and visualisation application (local checkout folder: `gplates_cc`; GitHub
`yebo-liu/VibePlates`, renamed from `yebo-liu/GPlates` on 2026-12-16; still private). Most of GPlates' own docs and code
say "GPlates" and that is fine - only the app's identity is VibePlates (see "VibePlates identity").
- Language: C++14, Qt (built with Homebrew Qt 6 since 2026-12-17; Qt 5.15 still builds), OpenGL
- Build system: CMake 3.16+
- Key dependencies: Qt 5.15 or 6, Boost, CGAL, GDAL, PROJ, GLEW, Qwt, ZLIB, Python (required)

## Upstream sync (this is a fork)
gplates_cc is a fork of GPlates/GPlates (remote `upstream`; fork remote `origin`). Upstream now
develops GPlates and pyGPlates on one branch, `main`; release tags (`PyGPlates-1.1.0`, ...) live
on `release/*` series branches. **Sync by merging `upstream/main`, never a release tag or series
branch** - a series branch freezes the other product's version, and `VersionFromGit.cmake` then
refuses to configure ("... has already been released N commit(s) back"). Last synced:
2026-12-09, `upstream/main` 23ec197fd (pyGPlates 1.1.0 content, GPlates 2.6 pre-release).
Upstream's own agent guidance (code style, versioning, changelogs) is in `AGENTS.md`; its build
section assumes a conda environment, which this fork does not use (see the build notes below).

## Architecture (Layered MVC)

```
model/              - Feature data model (FeatureHandle, GPGIM, property values)
property-values/    - Property value types
file-io/            - File I/O (GPML, GeoPackage, etc.)
app-logic/          - Computation engine (~260 files)
                      Layers, ReconstructGraph, topology resolution, velocity calc
presentation/       - View-model bridge (VisualLayer, ViewState, ReconstructionGeometryRenderer)
gui/                - Platform-independent GUI services (ColourSchemes, AnimationController)
view-operations/    - Rendered geometry preparation
qt-widgets/         - Qt5 UI (~600 files)
opengl/             - OpenGL rendering backend
canvas-tools/       - Interactive editing tools
maths/              - Vector/matrix/rotation math
utils/              - Generic utilities
global/             - Version, config, exceptions
api/                - Python bindings (pygplates)
cli/                - Command-line interface
```

## Key Subsystems

### Coloring Pipeline
```
Draw Style dialog -> StyleCategory -> StyleAdapter (DrawStyleAdapters.h; Python styles or C++ adapters)
  -> ColourStyleAdapter wraps a ColourScheme -> GenericColourScheme<PropertyExtractor>
  -> ColourPalette<T> maps property value to Colour
  -> the Colour is fixed when the rendered geometry is created (no deferred resolution)
```
- Since the upstream merge (2026-12-09) there is no ColourSchemeContainer, ColourSchemeDelegator,
  SingleColourScheme, ColourProxy or ColouringDialog - colouring is only via draw styles
  (Features > Manage Colouring opens the Draw Style dialog). `RenderedGeometryFactory` takes a
  plain `GPlatesGui::Colour`.
- Key files: src/gui/ColourScheme.h, DrawStyleAdapters.h, DrawStyleManager.h,
  src/qt-widgets/DrawStyleDialog.cc (built-in C++ categories are registered there)

### Topology & Subduction Zones
- Topological boundaries: ResolvedTopologicalBoundary (polygon), ResolvedTopologicalNetwork (deforming)
- Resolution: TopologyGeometryResolver, TopologyNetworkResolver (src/app-logic/)
- Sub-segments: ResolvedTopologicalSharedSubSegment links boundary features to plates
- Subduction polarity: gpml:subductionPolarity property ("Left"/"Right")
- Left/right plate detection: TopologyInternalUtils::is_resolved_topology_on_left_of_boundary_sub_segment()
- Polarity extraction: ReconstructionGeometryRenderer::get_subduction_polarity()

### Velocity & Convergence
- Core math: src/maths/CalculateVelocity.h (stage rotation -> velocity vector in cm/yr)
- Plate velocity: src/app-logic/PlateVelocityUtils.h (solve_velocities_on_surfaces)
- Boundary stats: src/app-logic/PlateBoundaryStats.h
  - PlateBoundaryStat: convergence velocity, obliquity, orthogonal/parallel components
  - get_convergence_velocity_orthogonal() > 0 = converging, < 0 = diverging
  - calculate_plate_boundary_stats() generates stats along topological sections

### Layer System
- app-logic: Layer wraps LayerTask (ReconstructLayerTask, TopologyGeometryResolverLayerTask, etc.)
- presentation: VisualLayer wraps Layer + VisualLayerParams
- ReconstructGraph manages layer dependency DAG

## Build Targets
- `gplates` - Main GUI application
- `gplates-no-gui` - Headless computation
- `gplates-unit-test` - Unit tests
- `pygplates` - Python module

## Custom Features Added

### Kinematic Consistency Colouring (new category)
Highlights plates whose motion contradicts their boundary type:
- **Convergent violation** (red): SubductionZone/OrogenicBelt boundaries where plates diverge
- **Divergent violation** (blue): MidOceanRidge/ContinentalRift boundaries where plates converge
- Files: `src/app-logic/KinematicViolationDetector.h/.cc`, `src/gui/KinematicConsistencyColourScheme.h/.cc`
- Exposed as a draw style: `KinematicConsistencyStyleAdapter` (src/gui/DrawStyleAdapters.h/.cc),
  registered in `DrawStyleDialog.cc`; colours configurable in the Draw Style dialog
- Left/right plate comes from `PolygonOnSphere::get_orientation()` via `PlateBoundaryStats`; before
  the upstream merge, orientation could be wrong for concave plates (missing closing edge, fixed
  upstream), which could swap left/right velocities and give false violations
- Uses `PlateBoundaryStats` at ~10-degree spacing for convergence detection
- Caches results per reconstruction time for performance
- **More rules** (2026-12-16, `KinematicRuleSettings` in KinematicViolationDetector.h): ridge
  obliquity (10°; ridge sections > 45° off the normal count as transforms and are skipped),
  transform not parallel to relative motion (5°), plate speed (20 cm/yr), absolute-flow subduction
  (opt-in; frame-dependent) - each an on/off `PythonCfgToggle` ("on"/"off", `PythonArgToggleWidget`),
  limit and colour, sampled at 1°; samples with < 0.1 cm/yr relative motion or the same plate on both
  sides are skipped. The old convergence check keeps its ~10° sampling and first-violation flagging,
  so it never depends on the new rules. Built-in styles: **Default = the old colouring (new rules
  off; also the category template, and a saved style without a rule's setting gets it off - so old
  sessions look the same)**, Extended Rules (+ obliquity, transform, speed), All Rules (+ absolute
  flow). Styles are registered by `register_kinematic_consistency_styles()` from the Draw Style
  dialog setup (they need Python, which starts after the main window); Add... works for the category.
  Results cached per reconstruction/time/rules via `get_kinematic_violations()`.

#### Polarity-aware convergence check (SubductionZone)
For `gpml:SubductionZone` sub-segments the detector now uses the feature's
`gpml:subductionPolarity` property to identify the overriding plate, instead of assuming
the overriding plate is on the left of the polyline:

- `subductionPolarity = "Left"`  → overriding = left plate, subducting = right plate, n_overriding = +n_left
- `subductionPolarity = "Right"` → overriding = right plate, subducting = left plate, n_overriding = -n_left
- `subductionPolarity = "Unknown"` or absent → emits a one-shot console warning and falls back to the
  legacy "left plate is overriding" check (gated by `USE_LEFT_IS_OVERRIDING_FALLBACK`)

Per-sample residual: `r = max(0, -(v_subducting - v_overriding) . n_overriding)`. A plate polygon is
flagged red if any sample on any of its subduction sub-segments has `r > 0` (i.e. the subducting plate
is moving away from the overriding plate). This matches vibeplate's convergence convention and removes
the spurious red flagging seen when a subduction polyline is authored "going the wrong way" around the
overriding plate. Other convergent/divergent feature types (OrogenicBelt, MidOceanRidge, ContinentalRift)
continue to use the polyline-direction-based `convergence_velocity_orthogonal` test.

### Absolute Frame Stats Dock (Phases 1 and 2)
Live, in-GUI display of global plate-model diagnostics that update on every reconstruction
resolve. Phase 1 ships two metrics; phases 2 and 3 will add the rest.

- **Net rotation magnitude** (°/Myr) — area-weighted lithosphere angular velocity at the
  session's anchor frame. Computed via the existing `NetRotationCalculator` over a 90×180
  lat/lon grid, networks excluded.
- **Surface RMS velocity** (mm/yr) — `sqrt(∫|v|² dA / ∫dA)` over every resolved
  `ResolvedTopologicalBoundary`. Cells outside any resolved boundary are skipped.
- Velocity finite-difference: 1 Myr, `T_PLUS_DELTA_T_TO_T` (matches PlateBoundaryStats). Stage
  rotations (RMS velocity, per-plate |omega|, drawn Euler poles) go through
  `calculate_plate_stage_rotation()` (AbsoluteFrameStats.h), which moves the time range where a
  plate has no rotation at one end, as upstream's net rotation does - so NR and RMS agree at a
  plate's oldest rotation. Since the upstream merge, net rotation weights grid samples equally,
  includes plates without a plate ID (as plate 0) and counts stationary plates in its area.
- Files: `src/app-logic/AbsoluteFrameStats.h/.cc`, `src/qt-widgets/AbsoluteFrameStatsDock.h/.cc`.
- Cache: per-`(reconstruction_time, anchor_plate_id)` in the dock; re-entrancy guard.
- UI: hidden by default. Window → "Show Absolute Frame Stats". A tab of the right-hand column.
- **Phase 2** (2026-12-16, `src/app-logic/FrameBoundaryStats.h/.cc`, same compute pass): trench
  migration |TM⊥| mean, signed mean (TM⊥ = -v_trench . n_overriding, + = retreat), std; median full
  spreading rate (ridge samples > 70° from the normal dropped); subduction and ridge length. Matches
  gplately's `tessellate_subduction_zones`/`tessellate_mid_ocean_ridges` (length-weighted, rigid
  plates, 0.5° samples - 10° spacing under-counts length ~9 %). Polarity from the section feature.
- **Time sweep**: `compute_absolute_frame_stats(proxies, time, anchor)` resolves at any time through
  the layer proxies; `GPlatesGui::FrameStatsSweep` (src/gui/FrameStatsSweep.h/.cc) runs a sweep one
  time per event-loop turn on the GUI thread (layer proxies aren't thread-safe), coarse-to-fine,
  cached per time and checked against layer-proxy subject tokens + anchor; after a change the
  previous sweep stays as grey lines. Charts: `FrameStatsChartsWidget` (QPainter - Homebrew's Qwt
  is Qt 6), click/Left/Right set the time; `FrameStatsSweepWidget` (from/to/step, Stop, Export CSV).
  Settings `gplates_cc/frame_stats/sweep_from|sweep_to|sweep_step|export_directory`. The dock skips
  computing while hidden unless its overlays are on.

### JSON Project Manifests (agent-editable projects)
A semantic plain-text project format (`.vproj`, JSON content) designed so agents/humans can manage
GPlates projects by editing JSON — unlike `.gproj`/`.gprojxml` which are opaque Scribe
object-graph dumps. Files: `src/presentation/ProjectManifest.h/.cc`; routing in
`src/gui/FileIOFeedback.cc` (open/save project + drag-drop) and `src/gplates_main.cc`
(command line: `gplates myproject.vproj`), and macOS Finder double-click
(`src/gui/GPlatesQApplication.cc` QFileOpenEvent; UTI `io.github.yebo-liu.vibeplates.vproj` conforming to
`public.json`, registered in `cmake/distribution/MacOSXBundleInfo.plist.in`). All "is this a
project file?" checks go through `FileIOFeedback::is_project_filename()`. UI: File → Open
Project / Save Project As (filter "VibePlates project (agent-editable)"; the default
"Project files" filter lists both `.gproj` and `.vproj`). Renamed 2026-12-17 from `.gplatesproj`
(and the older `.gproj.json`), format value `"gplates-project"` → `"vibeplates-project"`; the
old names and value are no longer accepted (the user's files were all converted; nobody else has
them). Open Project still content-sniffs a file with another extension.

Scope (deliberate): (1) files to load, (2) layer order, (3) per-layer rendering,
(4) anchor plate.
Layers are NOT created from the manifest — files load with normal auto-layer-creation and
the manifest *decorates* the resulting layers (matched by `file`+`type`, or `name` for
file-less layers like TPW). The anchor plate IS project state (`anchor_plate_id`, added
2026-11-15: it selects the reference frame); reconstruction time is NOT — it is preserved
across a manifest load. Loading a manifest clears the current session
first (saving it to recent sessions).

Window title / project identity: a session loaded from a manifest, or saved to one with Save
Project As, is *known by* that manifest - `SessionManagement::set_project_manifest_filename()`,
which emits the same `changed_project_filename` signal a `.gproj` does, so the window title
shows the project's name (`[N/M] VibePlates (version) - Name`, without the extension) and the
instance registry / agent `info` report it as `project_path`
(`SessionManagement::get_current_project_filename()` covers both kinds). It ends when the
session is cleared or another project/session is loaded. It is still not a scribe project:
`is_current_session_a_project()` is none, there is no unsaved-session-state tracking, and
Save Project (Cmd+S) still acts as Save As.

Schema (top-level keys: `format`="vibeplates-project" **required**, `version`=1, `description`,
`anchor_plate_id`, `plate_velocities` (bool, View > Show Plate Velocity Field), `files`, `layers`, `views` (see
"Saved views")). The `format` key guards against loading other JSON as a
project (Open Project on a non-manifest file fails safely without touching the session):
- `anchor_plate_id`: plate ID (non-negative whole number). Applied on load, written on save.
  Absent → 0, same as a `.gproj` without one (the session clear resets the anchor to its
  startup default; the manifest does NOT inherit the previous session's anchor). Invalid →
  warning, 0.
- `files`: array of paths, relative to the manifest's directory (absolute and `~/` also OK).
- `layers`: array in layers-dialog order (**first entry = topmost = drawn on top**). Listed
  layers move to the top in manifest order; unlisted layers keep relative order below.
  Entry keys: `file` (path as in `files`, or bare basename), `type`, `name` (custom name;
  matching key for file-less layers), `visible` (eye icon), `enabled` (layer active),
  `style`, plus per-type rendering keys:
  - RECONSTRUCT: `fill_polygons`, `fill_polylines`, `fill_opacity`, `fill_intensity`,
    `vgp_visibility_setting` (ALWAYS_VISIBLE|TIME_WINDOW|DELTA_T_AROUND_AGE),
    `vgp_earliest_time`, `vgp_latest_time`, `vgp_delta_t`, `vgp_draw_circular_error`
  - TOPOLOGY_GEOMETRY_RESOLVER: `fill_polygons`, `fill_opacity`, `fill_intensity`
  - TOPOLOGY_NETWORK_RESOLVER: `fill_rigid_blocks`, `fill_opacity`, `fill_intensity`,
    `show_segment_velocity`, `triangulation_colour_mode` (DRAW_STYLE|DILATATION_STRAIN_RATE|
    SECOND_INVARIANT_STRAIN_RATE|STRAIN_RATE_STYLE), `triangulation_draw_mode` (NONE|MESH|FILL)
  - VELOCITY_FIELD_CALCULATOR: `arrow_body_scale`, `arrowhead_scale`, `arrow_spacing`
  - RASTER: `opacity`, `intensity`, `surface_relief_scale`
  - TRUE_POLAR_WANDER: `pole_point_size`, `axis_line_width`
  - RECONSTRUCTION: `rotation_files` (all rotation files feeding this one tree; extra files are
    connected to the entry's layer and their own auto-created tree layers removed),
    `default_reconstruction_tree` (bool; else the first combined tree becomes default). Needed
    because `ReconstructGraph::auto_create_layer` gives each .rot its own tree and makes the newest
    the default - without `rotation_files` a multi-rotation model uses only the last-loaded file.
    Save writes both keys (`apply_reconstruction_tree_entries()` in ProjectManifest.cc).
- `style` (colouring): `"Category"`, `"Category/StyleName"`, or
  `{"category": ..., "name": ..., "config": {...}}`. Category/style/config-item names come
  from the DrawStyleManager — the reliable way to learn them is to set styles in the GUI and
  Save Project As `.vproj`, then read the output. Unknown styles/config → warning, style
  left at default. A requested config with no matching style clones the category template
  (same mechanism as project restore); styles are applied via the `DrawStyleDialog::reset()`
  hack (required — the dialog otherwise clobbers styles set directly on visual layer params).

Load semantics: fatal errors (unreadable/parse/format mismatch) abort before touching the
session; everything else is a warning (missing files skipped, unmatched entries, unknown
keys/values listed with valid alternatives) shown in one dialog. Round-trip: Save Project As
`.vproj` emits every supported key for every layer — the schema is self-documenting.

#### Agent command channel (drive a *running* instance from the CLI)
`src/gui/AgentCommandServer.h/.cc` (view commands in `src/gui/AgentViewCommands.cc`). Each
instance can watch a per-PID command file, so an agent can ask a running VibePlates to report
state, move the view, reload, screenshot or save/load a manifest **without GUI automation**.

**Opt-in**: the server runs only if Window > Allow AI Agents to Control This Window is checked
(QSettings `agent/command_channel_enabled`, default off - public builds must not be remotely
controllable by default; it applies to that window at once). Off = no `agent-commands/<pid>/` dir
and `"agent_channel": false` in the registry entry. Turning it on wipes the dir, so commands
written while off never run.

1. **Discover instances**: read `~/Library/Application Support/VibePlates/VibePlates/instances/<pid>.json`
   (InstanceRegistry: `pid`, `started_at`, `project_path`, `agent_channel`, `link_time`,
   `link_view`; written with QSaveFile because other instances delete entries they cannot parse).
   Skip dead PIDs (`kill -0`). Rank by `started_at` ascending = the N of the `[N/M]` prefix in
   window titles (M = number of running instances).
   (Builds before the VibePlates rename used `.../GPlates/GPlates/` and had no `agent_channel`
   field - the channel was always on.)
2. **Send a command** (atomic write: temp file in the same dir, then `mv`) to
   `~/Library/Application Support/VibePlates/VibePlates/agent-commands/<pid>/command.json`:
   `{"id": "<unique>", "command": "...", ...args}`. All paths must be absolute. Commands:
   - `info` → `files`, `layer_count`, `reconstruction_trees` (`[{rotation_files, default}]`),
     `reconstruction_time`, `anchor_plate_id`, `project_path`, plus the `get_view` fields.
   - `save_project_manifest {path, make_current?}`, `load_project_manifest {path}` (see below).
   - `set_time {time}` (0-10000 Ma); `set_anchor {plate_id}`.
   - `focus {feature_id} | {plate_id} | {lat, lon}`, optional `zoom` (100-100000 %) → `centre`,
     plus `matched` for a plate or `valid_time`/`name` for a feature. Focus and plate search use
     the rendered geometries, so only visible, enabled layers count.
   - `get_view` → `reconstruction_time`, `anchor_plate_id`, `view` (globe|map), `projection`,
     `camera {lat, lon}` (null if the map centre is off the map), `zoom`, `viewport`,
     `focused_feature_id`.
   - `reload {path} | {all: true}`, optional `force` → `reloaded`, `warnings` (files that load
     already marked unsaved are skipped unless `force`).
   - `save {path, copy_to?} | {all: true}` → `saved` (a loaded feature file over itself or as a copy; `all` = the
     files edited in this window). Needs agent control; refuses if the file changed on disk since it was loaded.
   - `adjust_rotation {action, ...}` (see Adjust Rotation panel).
   - `screenshot {path .png, width?, height?}` → `path`, `width`, `height` (renders the active
     view with `GlobeAndMapWidget::render_to_qimage` on opaque black, as on screen).
   - `set_projection {projection}` (orthographic = globe | rectangular | mercator | mollweide |
     robinson; the projection box's call) → the `get_view` fields.
   - `link {time?, view?, windows?, pids?, dialog?}` (`dialog: true` opens Window > Link Windows...): `time`/`view` = `true`/`"all"`, `false`/`"off"`, or
     `"selected"` with `windows` (ranks, the N of `[N/M]`) and/or `pids`; changes the setting for
     every window → `link_time`/`link_view` (this window linked?), `link_time_mode`/
     `link_view_mode`, `link_time_windows`/`link_view_windows` (ranks of linked windows; also in
     `info`). See Linked windows.
   - `get_issues {begin?, end?, step?, provider?, grid_spacing?, show_overlay?}` → `providers[]`
     (`name`, `issues[]` with id/category/severity/title/detail/time/lat/lon/feature_id/plate_id/
     magnitude), `topology_summaries[]` (src/gui/AgentIssueCommands.h/.cc).
   - `load_review_list {path, show?}` (src/gui/ProblemsAgentCommands.h/.cc; see Problems panel).
   - `pole_fit {show, plate_id, either_pole, apwp, paleo_positions, max_age, step, select, probe,
     screenshot, window_screenshot}` (registered by the Pole Fit panel).
   - `benchmark {from, to, step?, paint?}` → `median_ms`, `mean_ms`, `max_ms` per time step, and `*_with_paint`.
   - `plate_velocities {show?}` → `plate_velocities` (bool; see Plate velocities).
   - `views {action: list|save|show|delete, name}` → `views`, `written_to` (see Saved views).
   - `baseline {action, ...}` → what differs from another version of the model (see Compare with a baseline).
   - `snapshot {scope?}`, `topology {action, ...}`, `say`, `hand_off`, `control`, `agent_done` - see
     "Agent GUI editing" below.
   Panels add commands with `AgentCommandServer::register_command()`. Agent screenshots contain no
   globe text (labels).
3. **Poll** `.../agent-commands/<pid>/result.json` until its `id` matches: `{"ok", "error",
   "warnings", ...}`.

Save is dialog-free and side-effect-free (a snapshot: the window keeps its current project
name) unless `"make_current": true`, which makes it act like Save Project As - the window title
and `project_path` switch to the saved file. Load **replaces the session** (current one is saved
to recent sessions first) — send only when the user explicitly asks. The command file is
consumed (deleted) as soon as it's read; results are written atomically via QSaveFile.
User-level skill `~/.claude/skills/gplatesproj/` packages all of this (house style, model-folder
workflow, rotation-tree rule, `check_manifest.py` / `throwaway.py` / `gplates_cmd.py` scripts).
Typical agent workflow: "save your project" → `save_project_manifest` → edit the JSON →
`load_project_manifest` to apply.

#### Agent GUI editing (snapshot, topology tools, agent presence) - 2026-12-20
Modelled on agent browsers (ego-browser): a compact snapshot with handles, actions on handles through
the GUI's own machinery, a visible agent, and explicit control. `src/qt-widgets/AgentTopologyCommands.h/.cc`,
`src/qt-widgets/AgentPresence.h/.cc` (both installed in the ViewportWindow ctor).
- **Handles**: one per feature for the life of the window - `@P` plate polygons, `@N` networks, `@S`
  sections (a static ref table; never reused). Every command that takes a feature accepts a handle or
  a feature ID.
- **`snapshot {scope?}`** → `outline` (text: time/anchor/view; each plate in view with plate ID, type
  and its sections in order, `~` = used reversed; each section with the plates on its left/right,
  from `TopologyUtils::find_resolved_topological_sections`; topologies that did not resolve, with the
  reason from `TopologyResolveDiagnostics`; the topology being built/edited) plus `plates`,
  `sections`, `failures`, `topology` as JSON. "In view" = a vertex within ~95°/(zoom/100) of the view
  centre or containing it; `scope: "all"` lists everything.
- **`topology {action}`** drives the Build/Edit Topology tools (the engine computes intersections,
  reverse flags and the live preview; the user watches): `build {type: boundary|network|line}`,
  `edit {topology}`, `add {sections: [...], at?, interior?}` (focuses each section with a reconstruction
  geometry - drawn, else from the active layers' outputs, since section layers are often hidden - then
  `TopologyToolsWidget::handle_add_to_boundary()`), `remove {index | section}`, `state`, `apply` (edit;
  `handle_apply()`), `create {name?, plate_id?, begin?, end?, feature_type?, file?}` (build boundary/
  network; bypasses CreateFeatureDialog: `TopologyTools::create_topological_geometry_property()` +
  `ModelUtils::create_top_level_property`; file defaults to the first section's collection), `cancel`.
  Tool switches go through Choose Feature first (the build tool restores its saved focus on deactivation).
  Tested on Muller 2019 at 0 Ma: Nazca rebuilt from its 12 section handles, reverse flags identical to
  the original, created, resolved, neighbours correct. No undo (GPlates has none for topology edits).
- **Presence** (`AgentPresence`): `say {text, lat?, lon?}` shows "Agent: <text>" in a top bar (Stop /
  Take Over) and an orange agent cursor + caption on the globe/map (OVERLAY_LAYER child); topology
  actions set captions automatically. Control is `agent` or `user`: `hand_off {message}` gives it to the
  user (bar shows the message + Hand Back); Stop / Take Over also give it to the user; while the user
  has control, editing commands fail with a reason (`check_agent_has_control()`); `control` reports it;
  `agent_done` hides the bar and cursor. Looking commands always work.
- Not done yet (planned): a `vibeplates-agent` script runner over a socket (act/wait/observe in one
  round) and a guide printed by the build itself.

### Quick Open Project (File menu, Cmd+Shift+O)
`src/qt-widgets/QuickOpenProjectDialog.h/.cc`, wired in `ViewportWindow::connect_file_menu_actions()`
(action added in code, inserted after Open Project). A searchable list of the project files
(`.vproj`, `.gproj`, `.gprojxml`) in one user-chosen folder **and its
immediate subfolders** (not deeper - model folders are huge). Folder: user preference
`paths/quick_open_project_folder` (QSettings, so shared by all instances); asked for on first use,
"Change Folder..." to switch. Rescanned on every pop-up. Filter = every typed word must appear in
the name or subfolder. Up/Down or Ctrl+N/Ctrl+P (physical Control on macOS = `Qt::MetaModifier`)
move the selection. Return / Open Here -> `FileIOFeedback::open_project(path)` (same as File >
Open Project, incl. the unsaved-changes prompt); Cmd+Return / Open in New Window ->
`QProcess::startDetached(applicationFilePath(), {path})` (the command-line open path). The
project open in this window is shown in bold. `.gprojxml` is now also accepted by
`FileIOFeedback::is_project_filename()` (command line, drag-drop, Finder).

### Switching between instances (number keys)
`ViewportWindow::install_instance_switch_shortcuts()`: the plain keys 1-9 (and Option+1-9) raise the
N-th running VibePlates instance - the N of the `[N/M]` prefix in window titles (InstanceRegistry,
ordered by start time; M = how many are running, recounted on registry changes and when a window
becomes active, since a crashed instance leaves its entry behind). This replaces upstream's 1-9 = select canvas tool workflow tab
(`set_up_canvas_workflow_shortcuts()` is no longer called; tools keep their letter shortcuts).
Text fields and spin boxes still get typed digits (they claim plain keys via ShortcutOverride).
`0` is still Reset Zoom. Because a focused spin box keeps the digits, pressing
Return (time applied) or Escape (unfinished edit discarded) in the main window's
reconstruction time box leaves the box: `TimeControlWidget::leave_spinbox()` emits
`leave_requested()` (Return: only when the spin box still has focus, i.e. not on focus-out;
Escape: via `eventFilter()`), `ReconstructionViewWidget` focuses the active view (globe or
map), and if nothing takes focus the spin box clears its focus.
Plain `T` = Reconstruct to Time (focuses that time box) and Cmd+T (`Ctrl+T` in the .ui) = Split
Feature - swapped from upstream (`ViewportWindowUi.ui`, `CanvasToolBarDockWidgetUi.ui`, incl. the
Split Feature tooltip text).

### Layers panel is a dock (not a separate window)
Upstream's Layers window (`VisualLayersDialog`, a `Qt::Window` dialog) floated independently, so
with several instances in a tiling window manager (AeroSpace) one instance's Layers window covered
the others. It is now created with `Qt::Widget` and embedded in a `DockWidget` "Layers"
(`ViewportWindow::create_layers_dock()`, object name `Dock_Layers`), docked at the right, hidden
by default (upstream auto-opened it on the first layer; that is removed) - only Window > Show
Layers shows it. `VisualLayersDialog::reject()` is a no-op
so Escape can't blank the dock. Code that shows/hides it goes through the dock
(`set_visual_layers_dialog_visibility()`, `Dialogs::pop_up_visual_layers_dialog()`);
`dialogs().visual_layers_dialog()` is still the parent for its sub-dialogs (the dialog sits in a
scroll area inside the dock, so look for the dock among its ancestors). Dragged out to float,
the dock is a Qt::Tool window (macOS hides it while the instance is inactive).

### Side panels: one tabbed column, resizable in narrow (tiled) windows
Measured cause of "docked panels can't be resized / open at random widths" (2026-12-09): in an
AeroSpace tile (~780 px) the window was narrower than QMainWindow's minimum width (1077 px: central
widget 737 + canvas tool bar 115 + Layers 223), so every part sat at its minimum, the separator
could not move and `resizeDocks()` was a no-op; a panel's width was whatever was left when it opened.
Fixes (keep them - re-adding hard minimum widths brings the problem back):
- Central widget minimum ~350 px: `ResponsiveRow` (ReconstructionViewWidget.cc) hides optional
  controls when a row is too narrow - animation controls in the time bar; camera then mouse
  coordinates in the view bar. Projection combo and time slider shrink. Task Panel keeps its 183 px.
- No minimum widths on the right-hand docks: Layers and Feature Search sit in a scroll area
  (`wrap_in_scroll_area()`), Absolute Frame Stats already did.
- Feature (Task Panel), Layers, Feature Search, Absolute Frame Stats, Problems and Pole Fit are tabs of
  one right-hand column (`ViewportWindow::set_up_side_panels()`, tabs at the top), plus the former
  dialogs below; opening one from the Window menu raises its tab. With many tabs the dock tab bars
  elide titles and scroll (otherwise the window's minimum width grows on macOS).
- `DockSizeKeeper` (src/qt-widgets/DockLayout.h/.cc) remembers one size per dock area in QSettings
  (`gplates_cc/dock_size/right|bottom|...`, shared by all instances), saved when a separator drag
  ends, applied when a panel is shown/re-docked; default right width 320, never more than 45 % of
  the window or more than the central widget can give up.
- `DockSeparatorStyle` (QProxyStyle on the main window only): 7 px separators drawn as a thin line,
  highlighted on hover; the globe/Task Panel splitter handle is 7 px too.
To check layout minimums, measure in a narrow window (~780 px), not a wide one.

### VibePlates identity (app name, settings, bundle, copyright)
The app's name, tagline and links live in `src/gui/AppIdentity.h/.cc`; don't hard-code "GPlates"
as the app's own name (GPlates formats such as GPML keep their names).
- Settings: organisation and app "VibePlates", domain `yebo-liu.github.io` → preferences in
  `~/Library/Preferences/io.github.yebo-liu.VibePlates.plist`, data (instances, agent commands,
  linked-windows, log) in `~/Library/Application Support/VibePlates/VibePlates/`. On first start
  with empty preferences, `migrate_settings_from_gplates()` copies every `org.gplates.GPlates` key
  once (never deletes them). VibePlates and an official GPlates no longer share preferences.
- macOS bundle: target `gplates` builds `build/bin/VibePlates.app/Contents/MacOS/VibePlates`
  (install rules use `GPLATES_MACOS_BUNDLE_NAME`). The bundle id `io.github.yebo-liu.VibePlates`
  must equal the preferences domain exactly - a case-only difference makes the two write the same
  plist and overwrite each other's keys.
- Copyright: new files say `Copyright (C) 2026 Curtin University` (Curtin's IP Policy: staff
  work in the course of duties / with University resources is Curtin's; Yebo Liu is credited as
  author in README, AUTHORS.md, CITATION.cff). Modified GPlates files carry "Modified for
  VibePlates by Yebo Liu (Curtin University), 2026." (GPL v2 cl. 2(a)); run
  `scripts/vibeplates/check_change_notices.py --fix` after each upstream merge or feature, and add
  features to `CHANGES-VibePlates.md` (also the notice for files without a comment header).
- `README.md` is VibePlates' README; GPlates' own README is `README-GPlates.md`.
- App icon (2026-12-17, "cracked globe", colours "Terra" - `SCHEME` in make_icon.py):
  `cmake/distribution/app_icon/make_icon.py` draws it from a made-up plate layout (warped,
  weighted spherical Voronoi; `PLATE_SEED` picks it - deliberately not any real model's
  plates) and writes the .icns, .ico, the in-app 160 px PNG, `icon_1024.png` and `glyph.svg`
  (one-colour mark; the user's SketchyBar font gets it via
  `~/.config/sketchybar/plugins/add_vibeplates_glyph.py`, which restarts SketchyBar).

### Linked windows (Window > Link Windows...)
`src/gui/LinkedWindows.h/.cc`, independent of the agent opt-in. Time and view each have one
**setting shared by all windows**: Off, All Windows (every window, also ones started later), or
only the ticked windows (`SELECTED` + member PIDs). Set in the **Link Windows dialog**
(2026-12-19; replaced the Link Time / Link View submenus): a non-modal `QDialog` built in code by
`LinkedWindows::show_dialog()` / `refresh_dialog()` - Time and View check-box columns, an "All
windows (also ones opened later)" row (ticked = ALL, unticked = OFF), then one row per running
window (`[N/M]  project name`, this window in bold). Rows are rebuilt only when the running windows
change (checked every second while shown); check states follow the settings (also changes made in
another window, via `apply_settings()`). Ticking a window while in All starts from all running
windows (`toggle_window()`). Agent `link {dialog: true}` opens it. The action property
`vibeplates_palette_hidden` (honoured by `CommandPalette::add_menu_commands()`) hides menu items
from the palette; the link submenus used it. The window where the setting changes applies it
(`set_setting()` → `apply_settings()`; members not running dropped, no members = Off), then writes
`<AppData>/linked-windows/links.json` (`pid`, `seq`, `time`/`view`: `{mode, members}`; a plain
bool from the build before is read as all/off), which every instance watches all the time and
applies; it is also read at startup (All includes new windows, Selected does not) - but only if
another VibePlates is running: the first window started clears a leftover setting to Off, so
links start off (2026-12-18). History: per
window until 2026-12-16 (ticking one window did nothing alone), then all-or-nothing, then this. Linked instances
write `{time,view}.json` in the same folder atomically (`pid`, `seq`, value). Applied changes are
guarded and echo-checked so they are never re-published; publishing is throttled (time 30 ms,
view 16 ms): the first change is sent at once, later ones at most once per interval, and the last
one always. Turning a link on adopts the shared state if another running instance has the same
link on, otherwise publishes its own (links.json is written after that, so joining windows find
the leader's time/view). Registry fields `link_time`/`link_view` say whether that window is
linked; set with `InstanceRegistry::set_self_entry_field()`, they survive `write_self_entry()`.
Tested globe/map in all directions, incl. a MyModel time scrub (the follower ends on the last time
~0.5 s after the leader), and selected/all/off with 5 windows incl. clicking the menus. View link (2026-12-18) shares the whole view: projection type and central meridian (applied first, so a
follower switches globe/map with the leader), zoom, then the globe's orientation or, map to map in the same
projection, `MapTransform` centre and rotation exactly (lat/lon centre as fallback). Tested in both directions
through robinson/mollweide/orthographic/rectangular (get_view identical); map rotation and central meridian have
no agent command, so they were not tested by script. A map view whose centre is off the
map shares nothing (no centre). With PROJ 9.9 Robinson's inverse misses by ~2 m at some whole
latitudes, so `MapProjection`'s round-trip threshold is 1e-4 (was 1e-6), else those points (eg,
the centre after focusing on 20N) counted as off the map.
Fast path (2026-12-18): every state is also sent as a JSON datagram to the other running windows'
localhost UDP sockets (`QUdpSocket` bound to 127.0.0.1, port in the registry field `link_port`,
peer ports re-read at most once a second); received datagrams are applied once per event-loop turn,
newest only (per-sender seq), and their stamp makes the later file notification a no-op. Measured
send-to-apply latency, two windows: view 3 ms / time 2 ms by socket vs 37 / 73 ms by files (FSEvents).
Testing: `VIBEPLATES_NO_LINK=1` keeps a window out of all linking (`throwaway.py` sets it, so test
windows never move the user's); `VIBEPLATES_LINK_NO_SOCKET=1` disables the socket; `VIBEPLATES_LINK_LATENCY_LOG=<file>`
appends `channel via latency_ms pid` per applied change.

### Files changed on disk reload automatically (LoadedFileWatcher)
`src/gui/LoadedFileWatcher.h/.cc`, owned by `FileIOFeedback`; it hooks `FileIOFeedback::save_file`
(`confirm_write` + `WriteGuard`) and `reload_file` (`about_to_reload`). A change = size or mtime
differ from what VibePlates last read or wrote. Each loaded file and its directory are watched
(editors save by write-temp-then-rename, which drops a file watch); the file is re-added after each
signal; 400 ms debounce, then a check that the file has stopped changing; deferred while a modal
dialog is open. Auto-reload (status bar "Reloaded X - changed on disk") unless the feature
collection was *edited in VibePlates* since load/reload/save - tracked with a
`WeakReferenceCallback`, because many files load already marked unsaved (old GPML is upgraded,
rotation poles normalised). Otherwise a top `QToolBar` notice ("LoadedFileWatcherNoticeBar") offers
Reload from disk / Keep mine; deleted files are reported and stay loaded. Saving over a file that
changed on disk asks Overwrite / Reload Instead / Cancel. Project save never writes feature files.
The title gets a leading "• " when `LoadedFileWatcher::has_edited_files()` (signal
`edited_files_changed`): files edited in VibePlates since load/reload/save, or new unnamed files with
unsaved changes - not files flagged unsaved by loading. The red status-bar icon is unchanged.
File > Save All Changed Files is ⌥⌘S; Redo also has ⇧⌘Z.

### Plate velocities (View > Show Plate Velocity Field)
`src/presentation/PlateVelocityField.h/.cc`; action and agent command `plate_velocities` added by
`ViewportWindow::install_plate_velocities_action()`. One step instead of generating velocity
domain files and loading them (the CitcomS generator writes 12, one velocity layer each): ~10,300
evenly spaced points (Fibonacci lattice, ~2° apart) in one `gpml:MeshNode` multipoint feature, in a
feature collection that is registered unnamed and never saved (`create_file(file, false)`, tagged
`vibeplates:plate_velocity_points`, unsaved flag cleared so no prompts or "•"). Normal
auto-creation then makes a Reconstruct layer for the points (renamed "Plate Velocities (points)",
hidden) and a Velocity layer "Plate Velocities" connected to every topology layer; arrows are
thinned on screen by the layer's arrow spacing. Unticking unloads the collection (its layers go
with it); the check mark follows `file_state_changed`. `.vproj`: top-level `"plate_velocities"`
(bool, always written); the collection and the points layer are left out of `files`/`layers`, the
velocity layer is saved by name (arrow settings) and decorated by name on load (the field is
created right after the files load, before layer matching). Not in `.gproj` sessions. The command palette also matches a word without its last letter
(score 5), so "velocity" finds "Velocities".

### Saved views (View > Saved Views)
`src/presentation/SavedView.h/.cc` (the view and its JSON), `src/qt-widgets/SavedViewActions.h/.cc` (menu, dialog, agent
command `views`), 2026-12-23. A named time, anchored plate, projection, position, zoom and rotation; one menu item each, so
the command palette finds them by name. Held by `SessionManagement` (`get_saved_views()`, cleared with the session) and
kept only by `.vproj`: top-level `views`, `[{"name", "time", "anchor_plate_id", "projection", "lat", "lon", "zoom",
"rotation", "central_meridian"}]` - only `name` and something to show are needed; what is left out stays as it is.
Saving, renaming or deleting a view in a window known by a `.vproj` writes it to that file at once, replacing only the text
of `views` (`ProjectManifest::write_saved_views()`), after reading the file's views again (another window may have added
some); it refuses if the file has views that cannot be read. Opening a project does not go to a view: the time is still not
project state. The view is stored as position + rotation about the centre, not as the globe's orientation, so it can be
written by hand. Not saved when the centre of a map view is off the map.

### Speed of time steps (FeaturesAtTime, agent `benchmark`)
`src/app-logic/FeaturesAtTime.h/.cc` (2026-12-23) remembers the valid time of every topological feature
in the two topology resolver layer proxies, so resolving visits only the features that exist at the
time (same test as the resolvers, `ReconstructionFeatureProperties`; `invalidate()` wherever
`find_topological_*_features()` is called). Before, visiting ~4,000 features twice per step was nearly
half of a a full-plate model reconstruction. Medians per step, old / new way alternating in one build: a full-plate model
250-150 Ma 22.5 / 13.1 ms (39 / 30 with repaint), 550-500 Ma 16.5 / 7.4 (31 / 22); Muller 2019 150-50 Ma 51 / 44
(64 / 57). Plates, sections, failures, gaps identical at 16 + 7 ages. What is left in a full-plate model with repaint: the
native macOS slider and spin boxes ~28 %, filled polygons ~11 %, topologies ~5 %. Measure with the agent command
`benchmark {from, to, step?, paint?}` (restores the time; nothing else running, `sample` slows it).

### Command palette (View > Command Palette, Cmd+Shift+P)
`src/qt-widgets/CommandPalette.h/.cc`, installed by `CommandPalette::install(*this)` in the
ViewportWindow ctor (action at the top of `menu_View`; created on first use). A `QFrame` child of
the main window drawn over it (no OS window, so AeroSpace ignores it), max 640 x 420 px; filters
application mouse presses only while shown; closes on focus loss or a click outside. Commands are
gathered at each pop-up: every visible menu-bar action (top-level menus get `aboutToShow` emitted so
check states are current), canvas tools (letter shortcuts looked up from the dock's shortcut
actions), layers (toggle visibility), Quick Open projects (`paths/quick_open_project_folder`).
Number commands (`get_number_commands()`): "t 250" / "250 ma" time, "a 701" anchor, "p 101" →
`FeatureSearchDock::search_for()`. Recent IDs are in QSettings `gplates_cc/command_palette/
recent_commands`. The search box has `WA_InputMethodEnabled` off (the user's Pinyin input method
would otherwise hold letters in composition). Checked commands use a ✓ text column (the macOS
style draws item checkboxes only on the selected row). Keys are claimed in `ShortcutOverride`.
After running, focus goes to the globe/map first and the command runs on the next event-loop turn.

### Rotation navigation (Reconstruction menu)
`[` / `]` jump to the younger/older pole of the selected feature's plate (gpml:reconstructionPlateId)
in the loaded rotation files (disabled poles skipped); `{` / `}` jump to the younger/older topology
hand-off age (begin/end of valid time of topological features in visible, active topology layers),
landing 0.2 Ma on the older side (the user's rule: never probe exactly at a hand-off). Logic in
`src/gui/RotationNavigation.h/.cc`, actions in `src/qt-widgets/RotationNavigationActions.h/.cc`.
Camera rotation (upstream `[` / `]`) is now Cmd+[ / Cmd+]. Total Reconstruction Sequences / Poles
have "Follow selected plate" (on by default; filters, expands and selects the sequence covering the
current time); double-clicking a pole in Sequences sets the time. The sequence editor has a
read-only Rate column (`src/gui/StageRotationRates.h/.cc`): stage rate between consecutive enabled
poles, red above 2.5 °/Myr, orange over 3x the median of up to two neighbouring stages each side.

### Feature panel and bottom panel
The Task Panel is `FeaturePanelDock` (src/qt-widgets/FeaturePanelDock.h/.cc, "Dock_Feature"), the
first tab of the right-hand column (tabified before Layers in `set_up_side_panels()`), hidden by
default; the globe gets the full width. `FeaturePanelDock::get_tool_panel_use()` decides which canvas
tools show it (digitise, Modify/Move Pole, Build/Edit Topology, Measure, Small Circle), which restore
the previous state (Choose Feature) and which leave it (drag/zoom, vertex tools). Window > Show
Feature Panel; Full Screen hides it. `BottomPanelAutoShow` (src/qt-widgets/BottomPanelAutoShow.h/.cc)
shows the Clicked / Topology Sections dock on new Clicked rows or a topology tool and hides it when
the table is empty and no topology tool is active (once per event-loop turn; not in Full Screen);
"Keep Bottom Panel Open" (Window menu + a "Keep open" button), QSettings
`gplates_cc/bottom_panel/keep_open`. The bottom dock owns the bottom-right corner; DockSizeKeeper's
default bottom height is 200. `ReconstructionViewWidget::insert_task_panel()` is unused. Known: the
topology A/R/W shortcuts stop working if the user closes the Feature panel during a topology tool.

### Former dialogs are right-column tabs (Style, Rotations, Poles, Properties, Files, Log, Animate)
Draw Style, Total Reconstruction Sequences and Poles, Feature Properties, Manage Feature Collections,
Log and Animate are marked in `gui/Dialogs.cc` with `SidePanelDialogs::mark_as_side_panel()`
(src/qt-widgets/SidePanelDialogs.h/.cc); `QtWidgetUtils::pop_up_dialog()` calls
`SidePanelDialogs::pop_up()`, which on first pop-up moves the dialog into its own dock
(`Dock_<name>`: `Qt::Widget`, `wrap_in_scroll_area()`, tabbed into the right column, DockSizeKeeper)
and later shows the dock and raises its tab. An event filter ignores Escape/close and re-shows the
dialog if code hides it; `find_dock()` finds the dock among ancestors; views with Minimum/Fixed width
policies become Expanding. **Code that shows these dialogs must go through `pop_up()`** - a direct
`show()` before the first pop-up opens a window. The Rotations sequence editor is embedded and
non-modal (time can change while editing): Apply targets the editor's own feature; a callback on the
feature + its revision detects edits/unloads elsewhere; unapplied edits ask before being discarded.
Still separate dialogs: New Sequence, file Metadata, Export, Python console. Animate needs ~486 px.

### Model checks and the Problems panel
Shared interface `src/app-logic/ModelIssues.h/.cc`: `ModelIssue` (id, severity, category, title,
detail, optional time/lat/lon/feature_id/plate_id/magnitude+unit/geometry), `ModelIssueProvider`
(`collect_issues(app_state, time)`, optional `collect_issues_over_time_range`, which must not change
the app's time; the panel calls it one step at a time, begin == end), `ModelIssueRegistry::instance()`.
Providers (all run on the GUI thread, cached per time/model state):
- **Topology** (`src/app-logic/TopologyHealth.h/.cc`, categories "Topology"/"Networks"): topologies
  that did not resolve, with the reason (resolvers record it in `TopologyResolveDiagnostics`, keyed by
  reconstruct handle, ≤ 512 resolves kept); gap/overlap regions of resolved plate polygons on a 1°
  (or 0.5°) cell-centre grid, vibeplate mece definitions (overlap = Σ area x (count-1)); slab polygons
  excluded; cells under networks are not gaps (`rigid_gap_km2` keeps vibeplate's number); every
  enabled topology layer counts, hidden ones too. Matches pygplates exactly (Muller 2019, Merdith 2020).
  Category **"Jumps"** (2026-12-23): places where two lines of a ring do not meet and the resolver
  bridges them with a straight line of at least 50 km (`MIN_JUMP_ISSUE_KM`), one issue per place with
  both lines, how far apart they are, and the polygons that take it - also when both neighbours take the
  same jump, which leaves no gap or overlap (419 such cases in a full-plate model). Same lengths as vibeplate's
  `ring_chords` at 12 ages of a full-plate model. `get_issues` summaries have `jumps`.
  Overlay: View > Show Gaps and Overlaps (`action_Show_Gaps_And_Overlaps`; gaps red, overlaps orange,
  network overlaps yellow; main layer `TOPOLOGY_HEALTH_LAYER`), View > Fine Gap and Overlap Grid.
- **Rotation** (`src/app-logic/RotationHealth.h/.cc`, `RotationHealthProvider`): for the default
  tree's rotation files, recomputed on file/anchor/extend-option/feature changes, time-independent:
  crossover mismatch (angle between the two sequences' absolute rotations at the crossover; matches
  pygplates `find_crossovers`; swaps take the fixed plate's rotation 1e-4 Myr to the correct side;
  `@xo_ig` honoured), rates > 2.5 °/Myr and jumps (`src/app-logic/StageRotationRates.h/.cc`, moved
  from gui/), plates drawn unrotated, long-path poles, one-pole/duplicate/out-of-order/overlapping
  sequences, moving == fixed, discarded `.rot` lines. Problems older than the model's time range
  (oldest 10-Myr sample where ≥ 25 % of plates with features rotate) are INFO.
- **Crust ownership** and **Kinematics** (`src/app-logic/CrustOwnership.h/.cc`,
  `src/gui/ModelCheckIssueProviders.h/.cc`, `register_model_check_issue_providers()`): crust polygons
  of visible reconstruct layers on a plate polygon moving > 2 cm/yr relative to their own plate over
  both 1-Myr stages (the own.py rule; ≥ 25 % or ≥ 50,000 km² on a wrong host; one global equal-area
  lattice, ~5,000 km² per point; network points ignored); kinematic rule violations per boundary
  section at the worst sample, using the first visible layer's Kinematic Consistency style rules.
- **Paleomag** (Pole Fit panel): poles beyond 2 x A95.
- **Review** (`src/app-logic/ReviewListIssueProvider.h/.cc`): agent-written review lists, JSON
  `{"title","items":[{id,note,title?,time,lat,lon,feature_id,plate_id,severity}]}` or CSV with the same
  columns; Accept/Reject (+comment) written to `<list>.verdicts.json` (`{id: {verdict, comment, at}}`,
  QSaveFile); agent command `load_review_list`.
Problems panel (`src/qt-widgets/ProblemsDock.h/.cc`): Window > Show Problems (Cmd+Shift+M), F8 /
Shift+F8 next/previous; collects only while showing (300 ms debounce); click/Return sets the time,
focuses the feature, centres the view and highlights the geometry (two child layers of
`HIGHLIGHT_LAYER`); Scan... runs `collect_issues_over_time_range(t, t, step)` once per event-loop turn
with Cancel ("To" defaults to the 99.9th percentile of topology times). Settings
`gplates_cc/problems/{scan_from,scan_to,scan_step,hidden_categories,hidden_severities,review_list_dir}`.

### Compare with a baseline (View > Compare with a Baseline)
"Did this change break anything?" (2026-12-23). A baseline is another version of the loaded model: the loaded
files in the last or an earlier **git commit** (`git show rev:./file`), **another `.vproj`**, or **the model as it
is now** (unsaved edits written to a temp folder first). One submenu, `src/qt-widgets/BaselineActions.h/.cc`.
- `src/app-logic/BaselineModel.h/.cc`: the files are read into feature collections in no layer and no file list,
  and resolved outside the layer graph (`ReconstructContext` + `TopologyUtils::resolve_*`). Topologies find their
  sections by feature ID among *all* features in memory, so every ID and reference is read with a prefix
  (`baseline-N.`; `get_original_id()` removes it) - never load a second version of a file without that.
  Only GPML and the default tree's rotation files; default reconstruct and network parameters.
- `src/app-logic/BaselineComparison.h/.cc`: `BaselineComparisonProvider` ("Baseline" in the Problems panel,
  so F8, Scan and highlights work): summary, New / Fixed problems (topology issues only one version has: gap or
  overlap = under half its cells shared; jump = other lines and another place), Changed plates (areas whose plate
  ID differs on the grid; plates rotated > 0.005°), Changed lines (added, no longer used, moved > 2 km). Uses the
  session's anchor plate. Needs `TopologyHealthProvider::resolve()` / `analyse_resolved()` / `cell_plates`.
- Problems panel: a banner with the summary and "List only the differences" while comparing; old places of moved
  and removed lines in violet (200 ms after the time stops changing). Cleared when all files are unloaded.
- Agent: `baseline {action: commit|project|now|compare|clear, revision?, path?, time? | times?, show?,
  show_old_lines?}` → `comparisons[]`; the list is `get_issues {provider: "Baseline"}`.
- Checked: a full-plate model and Muller 2019 against themselves: no difference at 16 + 7 ages; a full-plate model against 54ab405:
  changed area to the km² and number of rotated plates as pygplates at 205, 300, 410 Ma. ~2.5 s to read a full-plate model,
  0.05-0.15 s per age.

### Adjust Rotation panel (Reconstruction > Adjust Rotation of Selected Plate, Cmd+J)
Try out another position of a plate at the current age before keeping it (2026-12-23). Typed as north / east / clockwise
about the plate's centre, or as the total pole (each updates the other); Up/Down step, Cmd+Return keeps, Escape cancels.
- `src/app-logic/RotationAdjustment.h/.cc`: finds the plate's sequences in the default tree's rotation files and
  changes them **in the loaded model**, so everything follows. The change A is in the anchor frame; per sequence
  `T' = R_fixed^-1 A R_fixed T`. At a crossover both sequences change; a missing pole is added (interpolated). Scope
  "this and all older" gives older poles the same fixed-frame change and carries it over older crossovers.
  `restore()` puts the originals and the unsaved flags back; a revision ID that is not ours = somebody else edited
  the sequence, and the adjustment ends without touching it. `PlateMove` = north/east/turn <-> rotation (exact).
- `src/qt-widgets/RotationAdjustDock.h/.cc`: rates on both sides, paleomagnetic poles moved (within A95, mean misfit),
  and new / fixed boundary problems at 13 (25) ages across the range that changes, one age per event-loop turn, with
  links to the ages. Uses the baseline machinery ("the model as it is now" at Start, ~2.5 s for a full-plate model; a baseline the
  user chose is left alone). Keep restores the original and then goes through
  `TotalReconstructionSequencesDialog::update_sequence()`, which keeps the .rot file's text copy in step; Undo Last.
- Saving during a try-out writes the model *without* it (`FileIOFeedback::about_to_save_file` / `finished_saving_file`).
- Agent: `adjust_rotation {action: start|set|state|keep|cancel|undo, plate_id, time?, north?, east?, clockwise? |
  pole: {lat?, lon?, angle?}, scope: this_age|this_age_and_older, check_boundaries?, show?}`; `set` answers after all checks.
- Checked with pygplates on a copy of a full-plate model (701 at 250 and 255 Ma, 501 at 200, 101 at 100 Ma): position exact at the
  age, unchanged at the neighbouring poles, crossovers as before; cancel and undo give the same saved file.

### Saves change only what was edited (UnchangedFileText)
`src/app-logic/UnchangedFileText.h/.cc` (2026-12-23), called by `FeatureCollectionFileIO::save_file()` for `.gpml` and
`.rot` when the file is already there (GUI, agent and project saves; not pygplates, not `.gpmlz`/`.grot`). Upstream writes
the whole file in its own layout: an unedited save changed 13,000-18,000 lines of a full-plate model's GPML files and ~1,000 of its .rot.
- GPML: the features on disk are read under the new header (IDs prefixed, as for baselines) and written; a feature whose
  result equals the loaded one's (apart from the revision) keeps its text, an edited one keeps the text of its other
  properties - if reading that gives the loaded feature, else it is written anew. The new header line (version) goes in
  with the first edit. Nothing changed = the file is not touched. Anything unexpected = the usual save.
- .rot: a line with the same plates, time, comment and pole (to the 4 decimals that are written; antipodes count) keeps its text.
- Checked: 66 files (a full-plate model, Muller 2019) saved unedited are byte-identical; after rotation and topology edits, pygplates
  reads the same as from a usual save (coordinates to 1e-14 degrees). One edited pole = 1 line. a full-plate model's 53 MB file: 3 s (was 1).

### Pole Fit panel (paleomagnetic poles vs the model)
`src/app-logic/PoleFit.h/.cc`, `src/gui/PoleFitModel.h/.cc`, `src/qt-widgets/PoleFitDock.h/.cc`;
Window > Show Pole Fit. Misfit = great-circle distance from the pole, rotated by its plate's rotation at
its age in the anchor frame (anchor 4 is the user's paleomag frame), to the north pole - or the closer
geographic pole with "Either pole" (`pole_fit/either_pole`); green ≤ A95, amber ≤ 2 x A95, red beyond.
Age range from the name prefix "A-B Ma" ("Ga" read as Ma). Recomputed only on anchor / pole layer /
rotation changes (subject tokens), not time steps (~20 ms for 570 poles). Model APWP of a plate on the
globe (+ its poles and A95 circles, present-day or paleo positions) and a paleolatitude probe chart.
Drawn in `OVERLAY_LAYER` (always active; side panels add child layers). Matches pygplates to ~1e-10°.

### Hover readout and boundary kinematics
`HoverReadoutWidget` (view bar, the last item `ResponsiveRow` hides; shows lat/lon itself while the
mouse-coordinates box is hidden, which happens first in narrow windows): plate under the cursor
(resolved plate polygons, then reconstructed polygons - "static..." layers first - then networks),
its velocity (session anchor, 1 Myr t+1→t via `calculate_plate_stage_rotation()`; network velocity
inside deforming networks) and the topmost visible numerical raster's value (`RasterPointSampler`,
64x64 cached tiles, reconstructed rasters too); 20 Hz throttle; data gathered once per reconstruction
by `GPlatesGui::PointReadout` (invalidated on `reconstructed` and `VisualLayers::changed`).
`BoundaryKinematicsWidget` (inserted in `TaskPanel::set_up_feature_tab`): on a Choose Feature click
on a boundary (or near a plate edge) shows convergence, parallel component, obliquity, both plates'
velocities and, for subduction zones, overriding/subducting plates and trench advance/retreat, via
`PointKinematics::calculate_boundary_kinematics` (PlateBoundaryStats on one sub-segment). Polarity is
read from the section's own feature (as the renderer's teeth); `KinematicViolationDetector` reads the
stat's boundary feature, which can differ for topological lines. Matches pygplates.

### Timeline strip (geological timescale under the time bar)
`src/qt-widgets/TimelineStrip.h/.cc`, data `src/gui/GeologicalTimescale.h/.cc` (ICS chart v2026/06,
generated from chart.ttl v2026-06.10, github.com/i-c-stratigraphy/chart, CC BY 4.0; the Ludlow end
was corrected to 422.7; to update, regenerate the rows and check each level tiles 0-4567 Ma). Added
under the time bar in the ReconstructionViewWidget constructor; View > Show Timeline is inserted
after Show Stars by `TimelineStrip::install_view_menu_action()` (after setupUi). Range = the
AnimationController start/end, old end on the left; shows eras/periods/epochs by width. Click/drag
sets the time through `set_view_time()`, coalesced by a 15 ms timer (newest wins). Ticks: the
selected plate's pole times and the topology hand-off ages from `RotationNavigation`
(`get_pole_times()` / `get_hand_off_ages()`), refreshed 150 ms after focus/file/layer changes;
clicking near a tick jumps to it exactly (hand-off + 0.2). Settings
`gplates_cc/timeline/{visible,show_pole_times,show_hand_off_ages}`.

### Build: Qt 6 (Homebrew)
Since 2026-12-17 the fork is built with Homebrew's Qt 6 (`qtbase`, `qtsvg`; 6.12) and Homebrew's
`qwt` (which is built for Qt 6). Upstream moved to Qt 6 too; Qt 5.15 still builds (below). Write
code that compiles with both: `QRegularExpression`, not `QRegExp`; key combinations with `|`
(`QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_P)`, `Qt::ALT | Qt::Key(Qt::Key_0 + n)`) - `+`
between `Qt::CTRL` / `Qt::SHIFT` and a key does not compile with Qt 6.
```
cmake -S . -B build -G "Unix Makefiles" -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_CXX_COMPILER_LAUNCHER=ccache -DQT_DIR=/opt/homebrew/lib/cmake/Qt6 \
  -DPython3_EXECUTABLE=/opt/homebrew/bin/python3.XY \
  -DQWT_INCLUDE_DIR=/opt/homebrew/opt/qwt/lib/qwt.framework/Headers \
  -DQWT_LIBRARY=/opt/homebrew/opt/qwt/lib/qwt.framework
cmake --build build --target gplates -j10
```
Check `otool -L build/bin/VibePlates.app/Contents/MacOS/VibePlates | grep -i -E "qt|qwt|python"`:
only `qtbase`/`qtsvg` frameworks (no `qt@5`), and Python the same 3.XY as `libboost_python3XY`.
When `boost-python3` moves to a newer Python, reconfigure for the same Python
(`cmake -U '_Python3_*' -U 'Python3_*' -DPython3_EXECUTABLE=/opt/homebrew/bin/python3.XY .`),
otherwise VibePlates starts with "Python Initialization Failed". GDAL 3.13 made
`GDALDriver::GetMetadata()` return `CSLConstList` (GdalRasterWriter.cc uses that type).

**Building with Qt 5.15 instead** (the fork's build until 2026-12-16): pin Qt 5 with `QT_DIR`
(`find_package(QT NAMES Qt6 Qt5)` picks Qt 6 if it can). Homebrew links Qt 6 headers into
`/opt/homebrew/include`, an include path for GDAL etc., so `src/CMakeLists.txt` puts the Qt 5 keg's
`include/` first (`GPLATES_QT5_PREFIX`). Qwt must then be built for Qt 5: Homebrew's `qwt` links
Qt 6, and linking it loads Qt 5 *and* Qt 6 into the process ("Class ... is implemented in both" at
startup, crashes). A Qt 5 Qwt is at `~/vibeplates-worktrees/deps/qwt-6.3.0-qt5` (Qwt 6.3.0 source,
`qmake` from qt@5, designer plugin off, install name made absolute with `install_name_tool -id`).
```
QWT=~/vibeplates-worktrees/deps/qwt-6.3.0-qt5/lib/qwt.framework
cmake -S . -B build-qt5 -G "Unix Makefiles" -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_PREFIX_PATH=/opt/homebrew/opt/qt@5 -DQT_DIR=/opt/homebrew/opt/qt@5/lib/cmake/Qt5 \
  -DPython3_EXECUTABLE=/opt/homebrew/bin/python3.XY \
  -DQWT_INCLUDE_DIR=$QWT/Headers -DQWT_LIBRARY=$QWT
```

## Conventions
- Smart pointers: GPlatesUtils::non_null_intrusive_ptr extensively used
- Visitor pattern: RenderedGeometryVisitor, ReconstructionGeometryVisitor, FeatureVisitor
- Qt signals/slots for inter-layer communication
- Boost.Optional for nullable returns

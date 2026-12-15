# VibePlates Development Notes (a fork of GPlates)

## Project Overview
VibePlates is an AI-built, agent-ready fork of GPlates, the open-source plate tectonics
reconstruction and visualisation application (local checkout folder: `gplates_cc`; GitHub
`yebo-liu/GPlates`, to be renamed VibePlates; still private). Most of GPlates' own docs and code
say "GPlates" and that is fine - only the app's identity is VibePlates (see "VibePlates identity").
- Language: C++14, Qt (upstream defaults to Qt 6; this fork is built with Homebrew Qt 5.15), OpenGL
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

### Absolute Frame Stats Dock (Phase 1)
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
- Phase 2 will add trench-orthogonal absolute migration (TM⊥) over `gpml:SubductionZone`
  sub-segments and median spreading rate over `gpml:MidOceanRidge` sub-segments.

### JSON Project Manifests (agent-editable projects)
A semantic plain-text project format (`.gplatesproj`, JSON content) designed so agents/humans can manage
GPlates projects by editing JSON — unlike `.gproj`/`.gprojxml` which are opaque Scribe
object-graph dumps. Files: `src/presentation/ProjectManifest.h/.cc`; routing in
`src/gui/FileIOFeedback.cc` (open/save project + drag-drop) and `src/gplates_main.cc`
(command line: `gplates myproject.gplatesproj`), and macOS Finder double-click
(`src/gui/GPlatesQApplication.cc` QFileOpenEvent; UTI `io.github.yebo-liu.vibeplates.gplatesproj` conforming to
`public.json`, registered in `cmake/distribution/MacOSXBundleInfo.plist.in`). All "is this a
project file?" checks go through `FileIOFeedback::is_project_filename()`. UI: File → Open
Project / Save Project As (filter "GPlates text project (agent-editable)"; the default
"Project files" filter lists both `.gproj` and `.gplatesproj`). Legacy `.gproj.json` / any
`.json` whose content has `"format": "gplates-project"` still opens (content-sniffed).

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
shows the project's name (`[N] GPlates (version) - Name`, without the extension) and the
instance registry / agent `info` report it as `project_path`
(`SessionManagement::get_current_project_filename()` covers both kinds). It ends when the
session is cleared or another project/session is loaded. It is still not a scribe project:
`is_current_session_a_project()` is none, there is no unsaved-session-state tracking, and
Save Project (Cmd+S) still acts as Save As.

Schema (top-level keys: `format`="gplates-project" **required**, `version`=1, `description`,
`anchor_plate_id`, `files`, `layers`). The `format` key is how GPlates distinguishes a manifest from other
`.json` files — drag-drop and CLI content-sniff it (GeoJSON without it still loads as a
feature collection; Open Project on a non-manifest JSON fails safely without touching the session):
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
  Save Project As `.gplatesproj`, then read the output. Unknown styles/config → warning, style
  left at default. A requested config with no matching style clones the category template
  (same mechanism as project restore); styles are applied via the `DrawStyleDialog::reset()`
  hack (required — the dialog otherwise clobbers styles set directly on visual layer params).

Load semantics: fatal errors (unreadable/parse/format mismatch) abort before touching the
session; everything else is a warning (missing files skipped, unmatched entries, unknown
keys/values listed with valid alternatives) shown in one dialog. Round-trip: Save Project As
`.gplatesproj` emits every supported key for every layer — the schema is self-documenting.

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
   Skip dead PIDs (`kill -0`). Rank by `started_at` ascending = the `[N]` prefix in window titles.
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
   - `screenshot {path .png, width?, height?}` → `path`, `width`, `height` (renders the active
     view with `GlobeAndMapWidget::render_to_qimage` on opaque black, as on screen).
   - `link {time?, view?}` → `link_time`, `link_view` (see Linked windows).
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

### Quick Open Project (File menu, Cmd+Shift+O)
`src/qt-widgets/QuickOpenProjectDialog.h/.cc`, wired in `ViewportWindow::connect_file_menu_actions()`
(action added in code, inserted after Open Project). A searchable list of the project files
(`.gplatesproj`, `.gproj`, `.gprojxml`, legacy `.gproj.json`) in one user-chosen folder **and its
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
N-th running GPlates instance - N is the `[N]` prefix in window titles (InstanceRegistry,
ordered by start time). This replaces upstream's 1-9 = select canvas tool workflow tab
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
- Layers, Feature Search and Absolute Frame Stats are tabs of one right-hand column
  (`ViewportWindow::set_up_side_panels()`, tabs at the top); opening one from the Window menu raises its tab.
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

### Linked windows (Window > Link Time / Link View Across Windows)
`src/gui/LinkedWindows.h/.cc`, independent of the agent opt-in, per window and not saved. Linked
instances write `<AppData>/linked-windows/{time,view}.json` atomically (`pid`, `seq`, value) and
watch that folder only while a link is on. Applied changes are guarded and echo-checked so they
are never re-published; publishing is throttled (time 100 ms, view 50 ms, always ending with the
latest value). Turning a link on adopts the shared state if another running instance has the same
link on, otherwise publishes its own. Registry fields are set with
`InstanceRegistry::set_self_entry_field()` and survive `write_self_entry()`. Map-view linking is
implemented but was only tested globe-to-globe.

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
The title gets a leading "• " while any file is unsaved (`UnsavedChangesTracker::
unsaved_feature_collections_changed`) - note files that load already unsaved show it at once.
File > Save All Changed Files is ⌥⌘S; Redo also has ⇧⌘Z.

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

### Build note: Homebrew Qt 6 headers
Homebrew links Qt 6 (`qtbase`, a dependency of qwt/vtk/...) into `/opt/homebrew/include`, which is
an include path for GDAL etc., so `<QtCore/QtCore>` could resolve to Qt 6 and fail
("division by zero in preprocessor expression" at `QT_CONFIG(...)`). `src/CMakeLists.txt` puts the
Qt 5 keg's `include/` first (`GPLATES_QT5_PREFIX`). Other Homebrew-upgrade breakages seen
(2026-12-05): GDAL 3.13 made `GDALDriver::GetMetadata()` return `CSLConstList`
(GdalRasterWriter.cc now uses that type); and when `boost-python3` moves to a newer Python
(`libboost_python3XY`), GPlates must be reconfigured for the same Python
(`cmake -U '_Python3_*' -U 'Python3_*' -DPython3_EXECUTABLE=/opt/homebrew/bin/python3.XY .`),
otherwise it starts with "Python Initialization Failed". Check with
`otool -L build/bin/VibePlates.app/Contents/MacOS/VibePlates | grep -i python` (both must be the same 3.XY).

Configuring a fresh build tree (Homebrew, Qt 5). Upstream's `find_package(QT NAMES Qt6 Qt5)` picks
Qt 6 if it can, so pin Qt 5 with `QT_DIR`; upstream's FindQwt.cmake no longer searches Qt 5 kegs,
so give Qwt explicitly:
```
cmake -S . -B build -G "Unix Makefiles" -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_PREFIX_PATH=/opt/homebrew/opt/qt@5 -DQT_DIR=/opt/homebrew/opt/qt@5/lib/cmake/Qt5 \
  -DPython3_EXECUTABLE=/opt/homebrew/bin/python3.XY \
  -DQWT_INCLUDE_DIR=/opt/homebrew/opt/qwt/lib/qwt.framework/Headers \
  -DQWT_LIBRARY=/opt/homebrew/opt/qwt/lib/qwt.framework
```

## Conventions
- Smart pointers: GPlatesUtils::non_null_intrusive_ptr extensively used
- Visitor pattern: RenderedGeometryVisitor, ReconstructionGeometryVisitor, FeatureVisitor
- Qt signals/slots for inter-layer communication
- Boost.Optional for nullable returns

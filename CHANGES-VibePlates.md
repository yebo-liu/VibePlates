# Changes VibePlates makes to GPlates

VibePlates is a fork of [GPlates](https://github.com/GPlates/GPlates). This file lists the changes
the fork makes, by area: what each change does, when it was made (the fork's commits, from
`git log upstream/main..HEAD --no-merges`) and the files it touches. It is also the GPL v2
clause 2(a) change notice for modified files that have no header comment to carry one (Qt Designer
`.ui` files, the macOS `Info.plist` template, icons, Markdown); every other modified GPlates file
says "Modified for VibePlates by Yebo Liu (Curtin University), 2026." in its header.

The changes are Copyright (C) 2026 Curtin University, written by Yebo Liu with Claude Code, and
distributed under the GNU General Public License, version 2 (see `COPYING`).

Files marked *(new)* were added by the fork; the others are GPlates files the fork modified. A
file's current fork diff is `git diff $(git merge-base HEAD upstream/main) HEAD -- <file>`.
Keep this file up to date when changes are added or GPlates is merged; run
`scripts/vibeplates/check_change_notices.py` after each merge.

## Checking plate models

### Kinematic consistency colouring
A draw style category that colours plates whose motion contradicts their boundary type: red where
plates diverge across a subduction zone or orogenic belt, blue where they converge across a
mid-ocean ridge or continental rift. Subduction zones use `gpml:subductionPolarity` to find the
overriding plate. Colours are configurable in the Draw Style dialog; results are cached per
reconstruction time.

- Commits: c951c29af, d74d81ed9 (2026-04-06); 8962cf076 (2026-05-05, polarity-aware check).
- Files: `src/app-logic/KinematicViolationDetector.h/.cc` *(new)*,
  `src/gui/KinematicConsistencyColourScheme.h/.cc` *(new)*, `src/gui/DrawStyleAdapters.h/.cc`,
  `src/gui/DrawStyleManager.cc`, `src/qt-widgets/DrawStyleDialog.cc`,
  `src/app-logic/CMakeLists.txt`, `src/gui/CMakeLists.txt`.
- **More rules** (2026-12-16): ridge obliquity, transform faults not parallel to relative motion,
  plate speed, and (opt-in) absolute-flow subduction, each with an on/off box, limit and colour.
  Built-in styles Default (the original colouring, unchanged), Extended Rules and All Rules; Add...
  works for this category. Commits 237414495, 6688bff0a. Files:
  `src/app-logic/KinematicViolationDetector.h/.cc`, `src/gui/KinematicConsistencyColourScheme.h/.cc`,
  `src/gui/DrawStyleAdapters.h/.cc`, `src/gui/PythonConfiguration.h`,
  `src/qt-widgets/PythonArgumentWidget.h`, `src/qt-widgets/DrawStyleDialog.h/.cc`.

### Problems panel and model checks
Window > Show Problems (Cmd+Shift+M): a list of the problems found in the loaded model at the
current time - topologies that did not resolve (with the reason), gaps and overlaps between plate
polygons (with area), rotation-file problems (crossover mismatches, rates over 2.5 °/Myr, plates
drawn unrotated, long-path poles, bad sequences), continental crust on a plate it does not move
with, kinematic rule violations, and paleomagnetic poles the model misses. Click (or F8) goes to the
problem: time, view, feature and a highlight. Scan... checks a whole time range. Agents can hand the
user a review list (JSON/CSV) to accept or reject item by item; the verdicts are saved next to it.
View > Show Gaps and Overlaps draws gaps (red) and overlaps (orange) on the globe.
Since 2026-12-23 it also lists "Jumps": places where two boundary lines do not meet and the polygon
bridges them with a straight line of 50 km or more, even where both neighbours do the same and no
gap shows.

- Commits (2026-12-16): 278f801da (shared interface), fa7af7f2e (topology), dca4858e2 (rotation),
  237414495, 6ff53d926 (crust ownership, kinematics), 8d479cacf, 02b38aaa8 (panel, review lists).
- Files: `src/app-logic/ModelIssues.h/.cc` *(new)*, `src/app-logic/TopologyHealth.h/.cc` *(new)*,
  `src/app-logic/TopologyResolveDiagnostics.h/.cc` *(new)*, `src/app-logic/RotationHealth.h/.cc`
  *(new)*, `src/app-logic/RotationHealthProvider.h/.cc` *(new)*,
  `src/app-logic/StageRotationRates.h/.cc` *(new; moved from gui/)*,
  `src/app-logic/CrustOwnership.h/.cc` *(new)*, `src/app-logic/ReviewListIssueProvider.h/.cc`
  *(new)*, `src/gui/ModelCheckIssueProviders.h/.cc` *(new)*, `src/gui/AgentIssueCommands.h/.cc`
  *(new)*, `src/gui/ProblemsAgentCommands.h/.cc` *(new)*, `src/qt-widgets/ProblemsDock.h/.cc`
  *(new)*, `src/qt-widgets/TopologyHealthOverlay.h/.cc` *(new)*,
  `src/app-logic/TopologyGeometryResolver.h/.cc`, `src/app-logic/TopologyNetworkResolver.h/.cc`,
  `src/view-operations/RenderedGeometryCollection.h`, `src/gui/AgentCommandServer.h/.cc`,
  `src/qt-widgets/ViewportWindow.cc`, the CMakeLists.

### Pole Fit panel
Window > Show Pole Fit: every loaded paleomagnetic pole's misfit to the model in the current anchor
frame (degrees and x A95; green, amber, red), sortable, filter by plate, summary line; click to go
to the pole. Draws a plate's model APWP with its poles and A95 circles; paleolatitude probe chart.
Agent command `pole_fit`.

- Commits: 8849b9a91, 2a03d81bb (2026-12-16).
- Files: `src/app-logic/PoleFit.h/.cc` *(new)*, `src/gui/PoleFitModel.h/.cc` *(new)*,
  `src/qt-widgets/PoleFitDock.h/.cc` *(new)*, `src/gui/AgentCommandServer.h/.cc`,
  `src/presentation/ViewState.cc`, `src/view-operations/RenderedGeometryCollection.h`,
  `src/qt-widgets/ViewportWindow.h/.cc`, the CMakeLists.

### Hover readout and boundary kinematics
The view bar shows the plate under the mouse, its velocity and the value of a visible raster.
Clicking a plate boundary shows its convergence rate, parallel component, obliquity, the plates on
both sides and, for subduction zones, the overriding plate and trench advance/retreat (Copy button).

- Commit: 25a73b3a6 (2026-12-16).
- Files: `src/app-logic/PointKinematics.h/.cc` *(new)*, `src/app-logic/RasterPointSampler.h/.cc`
  *(new)*, `src/gui/PointReadout.h/.cc` *(new)*, `src/qt-widgets/HoverReadoutWidget.h/.cc` *(new)*,
  `src/qt-widgets/BoundaryKinematicsWidget.h/.cc` *(new)*,
  `src/qt-widgets/ReconstructionViewWidget.cc`, `src/qt-widgets/TaskPanel.cc`, the CMakeLists.

### Timeline strip
A geological timescale under the time bar (ICS v2026/06 colours; eras, periods or epochs by
width) for the time slider's range; click or drag to set the time. Ticks mark the selected plate's
pole times and topology hand-off ages; click one to jump there. View > Show Timeline.

- Commit: ac4949f0c (2026-12-16).
- Files: `src/gui/GeologicalTimescale.h/.cc` *(new)*, `src/qt-widgets/TimelineStrip.h/.cc` *(new)*,
  `src/qt-widgets/ReconstructionViewWidget.cc`, `src/qt-widgets/ViewportWindow.cc`, the CMakeLists.

### Plate velocities in one step (View > Show Plate Velocity Field)
Velocity arrows of the topological plates over the whole globe, without generating velocity domain
files and loading them back: evenly spaced points (~2° apart) are made in memory and get one
velocity layer, "Plate Velocities", connected to every topology layer. Unticking removes it. Saved in
`.vproj` projects as `"plate_velocities": true`; agent command `plate_velocities`.

- Files: `src/presentation/PlateVelocityField.h/.cc` *(new)*, `src/presentation/CMakeLists.txt`,
  `src/presentation/ProjectManifest.cc`, `src/qt-widgets/ViewportWindow.h/.cc`.

### Absolute Frame Stats panel
Live global diagnostics updated on every reconstruction: net lithospheric rotation and surface RMS
plate velocity; optional Euler-pole markers on the globe and per-plate optimisation arrows for
oceanic plates with subduction-rule violations.

- Commits: 8962cf076 (2026-05-05); dbd7f5f8a, aba3ae592, eba38fc55 (2026-05-08, optimisation
  arrows, layout); 4820a9d3f (2026-05-17, Euler poles); 63190b060 (2026-12-09, stage-rotation time
  range as in GPlates' net rotation).
- Files: `src/app-logic/AbsoluteFrameStats.h/.cc` *(new)*,
  `src/app-logic/PlateOptimisationGradient.h/.cc` *(new)*,
  `src/qt-widgets/AbsoluteFrameStatsDock.h/.cc` *(new)*, `src/qt-widgets/ViewportWindow.h/.cc`,
  `src/app-logic/CMakeLists.txt`, `src/qt-widgets/CMakeLists.txt`.
- **Phase 2 and time sweep** (2026-12-16): trench-orthogonal migration (mean |TM⊥|, signed mean,
  + = retreat, std), median full spreading rate, subduction and ridge length (gplately's
  definitions); a time sweep charts every stat over a time range without changing the
  reconstruction time (click a chart to go there; Export CSV). The panel no longer computes while
  hidden. Commit d2a1a147b. Files: `src/app-logic/FrameBoundaryStats.h/.cc` *(new)*,
  `src/gui/FrameStatsSweep.h/.cc` *(new)*, `src/qt-widgets/FrameStatsChartsWidget.h/.cc` *(new)*,
  `src/qt-widgets/FrameStatsSweepWidget.h/.cc` *(new)*, `src/app-logic/AbsoluteFrameStats.h/.cc`,
  `src/qt-widgets/AbsoluteFrameStatsDock.h/.cc`.

### True Polar Wander layer
A manually added layer that rasterises the connected continent layers, solves for the combined
continental inertia tensor and draws the rotation pole, centre of mass and TPW axis (globe and map
views), with its own layer options widget.

- Commit: 068dbdd8f (2026-07-21).
- Files: `src/app-logic/TpwLayerParams.h/.cc`, `TpwLayerProxy.h/.cc`, `TpwLayerTask.h/.cc`,
  `TpwParams.h/.cc` *(all new)*, `src/maths/SolveSymmetric3x3.h/.cc` *(new)*,
  `src/presentation/TpwVisualLayerParams.h` *(new)*, `src/qt-widgets/TpwLayerOptionsWidget.h/.cc`
  *(new)*; layer registration in `src/app-logic/LayerInputChannelName.h/.cc`,
  `LayerProxyVisitor.h`, `LayerTaskRegistry.cc`, `LayerTaskType.h/.cc`,
  `src/presentation/LayerOutputRenderer.h/.cc`, `VisualLayerInputChannelName.cc`,
  `VisualLayerParamsVisitor.h`, `VisualLayerRegistry.cc`; `CMakeLists.txt` in `src/app-logic`,
  `src/maths`, `src/presentation`, `src/qt-widgets`.

### Feature Search panel (Cmd+F)
Search loaded features by type, name, plate ID, feature ID or description; a click selects the
feature and moves to a time when it exists; optional "active now" filter.

- Commits: a1c96747c, d87e646be (2026-05-21).
- Files: `src/qt-widgets/FeatureSearchDock.h/.cc` *(new)*, `src/qt-widgets/ViewportWindow.h/.cc`,
  `src/qt-widgets/CMakeLists.txt`.

### Compare with a baseline
View > Compare with a Baseline (2026-12-23): compares the loaded model with its files in a git commit, with another
project, or with the model as it was before some edits. The Problems panel lists new and fixed problems, areas on
another plate, plates with another rotation, and boundary lines added, removed or moved, at one time or over a
scan; where moved lines were is drawn on the globe. Agent command `baseline`.

- Files: `src/app-logic/BaselineModel.h/.cc`, `src/app-logic/BaselineComparison.h/.cc`,
  `src/qt-widgets/BaselineActions.h/.cc` *(new)*, `src/app-logic/TopologyHealth.h/.cc`,
  `src/app-logic/ModelIssues.h`, `src/qt-widgets/ProblemsDock.h/.cc`, `src/qt-widgets/ViewportWindow.cc`.

### Adjust Rotation panel
Reconstruction > Adjust Rotation of Selected Plate (2026-12-23): move a plate north, east or about its centre at the
current age, or type its total pole, and see the plates, rates, paleomagnetic misfits and boundary problems change
before keeping it. This age only, or this and all older poles. Agent commands `adjust_rotation` and `save`.

- Files: `src/app-logic/RotationAdjustment.h/.cc`, `src/qt-widgets/RotationAdjustDock.h/.cc` *(new)*,
  `src/gui/FileIOFeedback.h/.cc`, `src/gui/LoadedFileWatcher.h/.cc`, `src/gui/AgentViewCommands.cc`,
  `src/qt-widgets/BaselineActions.h`, `src/qt-widgets/ViewportWindow.cc`.

### Faster time steps
Topological features that do not exist at the reconstruction time are no longer visited at every step
(2026-12-23): on a full-plate model with ~4,000 topologies a reconstruction takes 42-55 % less time.
Agent command `benchmark` times a range of steps.

- Files: `src/app-logic/FeaturesAtTime.h/.cc` *(new)*,
  `src/app-logic/TopologyGeometryResolverLayerProxy.h/.cc`,
  `src/app-logic/TopologyNetworkResolverLayerProxy.h/.cc`, `src/gui/AgentViewCommands.cc`.

### Saves change only what was edited

Saving a `.gpml` or `.rot` file over itself keeps the text of every feature, property and rotation line that was not
edited (2026-12-23), so git diffs show the edit; an unedited file is not touched.

- Files: `src/app-logic/UnchangedFileText.h/.cc` *(new)*, `src/app-logic/FeatureCollectionFileIO.cc`,
  `src/app-logic/BaselineModel.cc`, `src/app-logic/CMakeLists.txt`.

## Projects

### Text projects (`.vproj`, JSON)
An agent-editable project format: files to load, layer order, per-layer rendering and draw styles,
reconstruction trees (`rotation_files`), anchor plate. Opened from File > Open Project, the
command line, drag and drop and Finder (exported file type); saved by Save Project As. The window
title shows the project's name. XML projects (`.gprojxml`) are also accepted. Named
`.gplatesproj` (format value `"gplates-project"`) until 2026-12-17, when it became `.vproj`
(`"vibeplates-project"`); the old names are no longer opened.

- Commits: f0b8ef036 (2026-07-21); 039148b8e, 0e07273bb (2026-11-15); cbcbc8c71 (2026-11-24);
  the `.vproj` rename (2026-12-17).
- Files: `src/presentation/ProjectManifest.h/.cc` *(new)*, `src/gui/FileIOFeedback.h/.cc`,
  `src/gplates_main.cc`, `src/gui/GPlatesQApplication.h/.cc` (Finder open events),
  `src/presentation/ProjectSession.cc`, `src/presentation/SessionManagement.h/.cc`,
  `src/qt-widgets/ViewportWindow.cc`, `src/qt-widgets/QuickOpenProjectDialog.h/.cc`,
  `src/gui/LinkedWindows.cc`, `src/gui/AgentCommandServer.cc`, `cmake/distribution/MacOSXBundleInfo.plist.in` (document
  and exported type for `.vproj`), `src/presentation/CMakeLists.txt`.

### Saved views

View > Saved Views keeps named views (time, anchored plate, projection, position, zoom) in the `.vproj` project
(2026-12-23). Agent command `views`.

- Files: `src/presentation/SavedView.h/.cc`, `src/qt-widgets/SavedViewActions.h/.cc` *(new)*,
  `src/presentation/ProjectManifest.h/.cc`, `src/presentation/SessionManagement.h/.cc`,
  `src/qt-widgets/ViewportWindow.cc`, `src/presentation/CMakeLists.txt`, `src/qt-widgets/CMakeLists.txt`.

### Quick Open Project (Cmd+Shift+O)
A searchable list of the project files in one chosen folder and its immediate subfolders; open
here or in a new window.

- Commit: e06568c92 (2026-11-27).
- Files: `src/qt-widgets/QuickOpenProjectDialog.h/.cc` *(new)*, `src/gui/FileIOFeedback.h/.cc`,
  `src/qt-widgets/ViewportWindow.h/.cc`, `src/qt-widgets/CMakeLists.txt`.

## Agent command channel
Each running instance watches `<AppDataLocation>/agent-commands/<pid>/command.json`; commands
`info`, `save_project_manifest`, `load_project_manifest`; results in `result.json`.

- Commits: 5372a2566 (2026-11-15); cbcbc8c71 (2026-11-24).
- Files: `src/gui/AgentCommandServer.h/.cc` *(new)*, `src/qt-widgets/ViewportWindow.cc`,
  `src/gui/CMakeLists.txt`.
- **Opt-in and view commands** (2026-12-16): off by default (Window > Allow AI Agents to Control
  This Window); new commands `set_time`, `set_anchor`, `focus`, `get_view`, `reload`,
  `screenshot`, `link`. Commit cceb406c9. Files: `src/gui/AgentCommandServer.h/.cc`,
  `src/gui/AgentViewCommands.h/.cc` *(new)*, `src/gui/InstanceRegistry.h/.cc`.

### Agents work in the GUI: snapshot, topology tools, visible agent (2026-12-20)
Agent commands modelled on agent browsers: `snapshot` describes the plates in view with handles (`@P3`,
`@S12`) and their sections and neighbours; `topology` builds and edits plate polygons and networks
through the Build/Edit Topology tools (intersections, reverse flags and the live preview are the
tools' own); a bar shows what the agent is doing (Stop / Take Over) and an agent cursor marks the
place; `hand_off` asks the user to do something and editing waits until they hand control back.

- Files: `src/qt-widgets/AgentTopologyCommands.h/.cc`, `src/qt-widgets/AgentPresence.h/.cc` *(new)*,
  `src/qt-widgets/TopologyToolsWidget.h` (engine accessor), `src/qt-widgets/ViewportWindow.cc`,
  `src/qt-widgets/CMakeLists.txt`.

## Several windows

### Linked windows
Window > Link Windows... (a dialog with Time and View check boxes per window, and for all windows;
it replaced the Link Time / Link View submenus on 2026-12-19) keeps the reconstruction time, or the
whole view
(projection, central meridian, zoom, and the globe's orientation or the map's centre and rotation;
since 2026-12-18 - before that centre and zoom only), the same across running instances: Off, All Windows (also
windows opened later), or only the windows you tick. The setting is shared by all running
windows; links start off (a setting left from windows that have all closed is cleared). Changes go
straight to the other windows over a localhost socket (a few ms; the shared files remain as the
fallback and for windows opened later). The first change is sent at once. Commits cceb406c9 (2026-12-16, per-window links),
f9ab46cc8 (links apply to all windows), 9a021b47e (Off / All Windows / ticked windows). Files: `src/gui/LinkedWindows.h/.cc` *(new)*,
`src/gui/InstanceRegistry.h/.cc`, `src/qt-widgets/ViewportWindow.cc`. Agent command
`set_projection` (`src/gui/AgentViewCommands.cc`). Map round-trip threshold for PROJ 9.9's Robinson
inverse (`src/gui/MapProjection.cc`).

### Instance registry, numbered windows, switching between instances
Each instance registers itself (`<AppDataLocation>/instances/<pid>.json`); window titles start
with `[N/M]` (window N of M running; `[N]` before 2026-12-16); keys 1-9 (and Option+1-9) raise the N-th instance (replacing GPlates' 1-9 canvas-tool
workflow tabs); Cmd+` cycles instances; the window title lists the loaded files when no project is
open.

- Commits: 5207fe496, 7947de052, 0a6ada6c6 (2026-05-20); 63e4f21d8 (2026-05-21); 861ac7312
  (2026-07-21, crash fix on quit); 777a83527 (2026-11-27).
- Files: `src/gui/InstanceRegistry.h/.cc` *(new)*, `src/gui/MacOSWindowUtils.h/.mm` *(new)*,
  `src/qt-widgets/ViewportWindow.h/.cc`, `src/qt-widgets/VisualLayersDialog.h/.cc`,
  `src/qt-widgets/CanvasToolBarDockWidget.cc`, `src/CMakeLists.txt` (AppKit),
  `src/gui/CMakeLists.txt`.

### Side panels
The Layers window became a docked panel; Layers, Feature Search and Absolute Frame Stats are tabs
of one right-hand column; panels resize in narrow (tiled) windows and their size is remembered.

- Commit: 5f8b18dfc (2026-12-09).
- Files: `src/qt-widgets/DockLayout.h/.cc` *(new)*, `src/gui/Dialogs.cc`,
  `src/qt-widgets/ViewportWindow.h/.cc`, `src/qt-widgets/VisualLayersDialog.h/.cc`,
  `src/qt-widgets/ReconstructionViewWidget.cc`, `src/qt-widgets/FeatureSearchDock.cc`,
  `src/qt-widgets/AbsoluteFrameStatsDock.cc`, `src/qt-widgets/CMakeLists.txt`.
- **Feature panel and bottom panel** (2026-12-16): the Task Panel is the "Feature" tab of the
  right-hand column, opened automatically by tools that need it, so the globe gets the full width;
  the Clicked / Topology Sections panel opens only when needed ("Keep open" toggle). Commit
  c0cce87c5. Files: `src/qt-widgets/FeaturePanelDock.h/.cc` *(new)*,
  `src/qt-widgets/BottomPanelAutoShow.h/.cc` *(new)*, `src/qt-widgets/DockLayout.h/.cc`,
  `src/gui/FullScreenMode.cc`, `src/gui/LoadedFileWatcher.h/.cc`, `src/gui/FileIOFeedback.h`,
  `src/qt-widgets/ViewportWindow.cc`.
- **Dialogs become tabs** (2026-12-16): Style, Rotations, Poles, Properties, Files, Log and Animate
  open as tabs of the right-hand column instead of separate windows (a tiling window manager no
  longer gets extra tiles); the rotation sequence editor is inside the Rotations tab and no longer
  modal, so time can change while editing. Commits f4d5e74e5, fa6562b8b. Files:
  `src/qt-widgets/SidePanelDialogs.h/.cc` *(new)*, `src/gui/Dialogs.cc`,
  `src/qt-widgets/QtWidgetUtils.cc`, the dialogs' `.h/.cc/.ui` files.

## Keyboard and fixes

- **Topology tool shortcuts**: `R` (Remove) works, Adjust Pole Estimate moved to `K`, `W` and
  Cmd+Return apply. Commit d2f6ca638 (2026-05-17). Files:
  `src/qt-widgets/CanvasToolBarDockWidgetUi.ui`, `src/qt-widgets/TopologyToolsWidget.h/.cc`.
- **Reconstruction time box**: Return and Escape leave the box. Commits 37d02375f, 36afc96df
  (2026-11-27). Files: `src/qt-widgets/TimeControlWidget.h/.cc`,
  `src/qt-widgets/ReconstructionViewWidget.cc`.
- **`T` = Reconstruct to Time, Cmd+T = Split Feature** (swapped). Commit d433d6473 (2026-12-09).
  Files: `src/qt-widgets/ViewportWindowUi.ui`, `src/qt-widgets/CanvasToolBarDockWidgetUi.ui`.
- **Map projection switching**: forced map repaint; PROJ failures caught and logged. Commit
  c99830843 (2026-05-14). Files: `src/qt-widgets/GlobeAndMapWidget.cc`,
  `src/qt-widgets/MapCanvas.cc`.

- **Files changed on disk** (2026-12-16): loaded files edited outside the app reload
  automatically (or ask, if also edited in the app); saving over a file changed on disk asks
  first; "• " in the title while files are unsaved; File > Save All Changed Files (⌥⌘S); Redo
  also on ⇧⌘Z. Commits 57c13c659, ace2f4a97. Files: `src/gui/LoadedFileWatcher.h/.cc` *(new)*,
  `src/gui/FileIOFeedback.h/.cc`, `src/gui/UnsavedChangesTracker.h/.cc`,
  `src/qt-widgets/ViewportWindow.cc`, `src/gui/CMakeLists.txt`.
- **Command palette** (Cmd+Shift+P, 2026-12-16): run any menu action, canvas tool, layer toggle
  or Quick Open project by typing; "t 250", "a 701", "p 101". Commit d6f5f7941. Files:
  `src/qt-widgets/CommandPalette.h/.cc` *(new)*, `src/qt-widgets/FeatureSearchDock.h/.cc`,
  `src/qt-widgets/ViewportWindow.cc`, `src/qt-widgets/CMakeLists.txt`.
- **Rotation navigation** (2026-12-16): `[` / `]` step to the selected plate's pole times, `{` /
  `}` to topology hand-off ages (0.2 Ma on the older side); camera rotation moved to Cmd+[ /
  Cmd+]; the rotation windows follow the selected plate; a Rate column (°/Myr) in the sequence
  editor flags spikes. Commit a277fb93a. Files: `src/gui/RotationNavigation.h/.cc`,
  `src/gui/StageRotationRates.h/.cc`, `src/qt-widgets/RotationNavigationActions.h/.cc` *(new)*,
  `src/qt-widgets/TotalReconstructionSequencesDialog.h/.cc`,
  `src/qt-widgets/TotalReconstructionPolesDialog.h/.cc`,
  `src/qt-widgets/EditTotalReconstructionSequenceWidget.h/.cc` and its `.ui`,
  `src/qt-widgets/ViewportWindowUi.ui`, `src/qt-widgets/ViewportWindow.cc`.

## Identity, build and release

- **Renamed VibePlates** (2026-12-16): window title, About box, application and settings names
  (preferences no longer shared with GPlates; GPlates' preferences copied once on first start),
  macOS bundle `VibePlates.app` with identifier `io.github.yebo-liu.VibePlates`, text-project
  type identifier `io.github.yebo-liu.vibeplates.gplatesproj` (`.vproj` since 2026-12-17). Files: `src/gui/AppIdentity.h/.cc`
  *(new)*, `src/gui/GPlatesQApplication.cc`, `src/qt-widgets/ViewportWindow.cc`,
  `src/qt-widgets/AboutDialog.cc`, `src/qt-widgets/AboutDialogUi.ui`, `src/CMakeLists.txt`,
  `cmake/distribution/MacOSXBundleInfo.plist.in`, `cmake/modules/Install.cmake`,
  `cmake/modules/InstallSharedLibraryDependencies.cmake`, `src/file-io/StandaloneBundle.cc`,
  `src/gui/CMakeLists.txt`.
- **Release preparation** (2026-12-16): this file, `README.md` (VibePlates README; GPlates' README
  moved unchanged to `README-GPlates.md`), `AUTHORS.md` (VibePlates section), `CITATION.cff`
  *(new)*, `scripts/vibeplates/check_change_notices.py` *(new)*, change notices in the headers of
  modified files, Curtin University copyright lines in the fork's new files.
- **App icon**: since 2026-12-17 a "cracked globe" (colours "Terra") - a globe split into
  made-up plates by dark gaps (sand and blue plates, one white; two boundaries red like
  subduction zones), on a macOS rounded square. The plates are a fixed random layout, not
  Earth's. Before that, a globe with one subduction zone and a "cc" badge (commits b657642fa,
  2026-04-06; dc1c270a2, 2026-12-05). Files: `cmake/distribution/gplates_desktop_icon.icns`,
  `gplates_desktop_icon.ico`, `src/qt-resources/GPlates-icon-160x160-opaque.png`,
  `cmake/distribution/app_icon/icon_1024.png`, `glyph.svg` (one-colour mark) and `make_icon.py`.
- **macOS bundle identifier**: a valid, stable identifier. Commit ebdbe08e8 (2026-11-24),
  superseded by the rename above. File: `src/CMakeLists.txt`.
- **Qt 6** (2026-12-17): built with Homebrew's Qt 6 and Qwt; the fork's code no longer uses
  Qt 5-only APIs (`QRegExp`, `+` in key combinations); Qt 5.15 still builds. Files:
  `src/presentation/ProjectManifest.cc`, `src/qt-widgets/CommandPalette.cc`,
  `src/qt-widgets/ProblemsDock.cc`, `src/qt-widgets/TopologyToolsWidget.cc`,
  `src/qt-widgets/ViewportWindow.cc`.
- **Building with current Homebrew**: Qt 5 headers searched before Homebrew's Qt 6. Commit
  7f98c7962 (2026-12-09). File: `src/CMakeLists.txt`.
- **`.gitignore`**: `.DS_Store` and the icon build directory. Commit e864c921d (2026-05-05).
- **Version 1.0.0** (2027-01-01): VibePlates has its own version number, shown in the title, About box, log and
  `--version` next to the GPlates version it is based on. Files: `cmake/modules/VersionRelease.cmake`,
  `src/global/Version.h`, `src/global/Version.cc.in`, `src/gplates_main.cc`, `src/app-logic/LogModel.cc`,
  `src/app-logic/GPlatesQtMsgHandler.cc`, `src/file-io/LogToFileHandler.cc`, `src/qt-widgets/AboutDialog.cc`,
  `src/qt-widgets/PythonConsoleDialog.cc`, `src/qt-widgets/ViewportWindow.cc`, `src/CMakeLists.txt`.
- **Download for macOS** (2027-01-01): `scripts/vibeplates/package_macos.sh` *(new)* makes a disk image with everything
  inside, for macOS 11 or later on Apple Silicon. Pre-compiled headers work on macOS (`src/CMakeLists.txt`).
- **Documentation** (2027-01-01): `docs/vibeplates/project-format.md`, `docs/vibeplates/agent-control.md` and
  `docs/images/vibeplates.png`, `docs/images/vibeplates-demo.gif` *(new)*.
- **Developer notes**: `CLAUDE.md` (GPlates' short `CLAUDE.md` replaced by the fork's notes),
  updated with most of the commits above.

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

- Commits: 9ac6a7306, 19741636e (2026-04-06); 247a321b9 (2026-05-05, polarity-aware check).
- Files: `src/app-logic/KinematicViolationDetector.h/.cc` *(new)*,
  `src/gui/KinematicConsistencyColourScheme.h/.cc` *(new)*, `src/gui/DrawStyleAdapters.h/.cc`,
  `src/gui/DrawStyleManager.cc`, `src/qt-widgets/DrawStyleDialog.cc`,
  `src/app-logic/CMakeLists.txt`, `src/gui/CMakeLists.txt`.

### Absolute Frame Stats panel
Live global diagnostics updated on every reconstruction: net lithospheric rotation and surface RMS
plate velocity; optional Euler-pole markers on the globe and per-plate optimisation arrows for
oceanic plates with subduction-rule violations.

- Commits: 247a321b9 (2026-05-05); d88c47d10, f416dbd15, 8327860f0 (2026-05-08, optimisation
  arrows, layout); bd7686b79 (2026-05-17, Euler poles); 33ac46c2b (2026-12-09, stage-rotation time
  range as in GPlates' net rotation).
- Files: `src/app-logic/AbsoluteFrameStats.h/.cc` *(new)*,
  `src/app-logic/PlateOptimisationGradient.h/.cc` *(new)*,
  `src/qt-widgets/AbsoluteFrameStatsDock.h/.cc` *(new)*, `src/qt-widgets/ViewportWindow.h/.cc`,
  `src/app-logic/CMakeLists.txt`, `src/qt-widgets/CMakeLists.txt`.

### True Polar Wander layer
A manually added layer that rasterises the connected continent layers, solves for the combined
continental inertia tensor and draws the rotation pole, centre of mass and TPW axis (globe and map
views), with its own layer options widget.

- Commit: eabeef800 (2026-07-21).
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

- Commits: fbbce9d03, bed4a4942 (2026-05-21).
- Files: `src/qt-widgets/FeatureSearchDock.h/.cc` *(new)*, `src/qt-widgets/ViewportWindow.h/.cc`,
  `src/qt-widgets/CMakeLists.txt`.

## Projects

### Text projects (`.gplatesproj`, JSON)
An agent-editable project format: files to load, layer order, per-layer rendering and draw styles,
reconstruction trees (`rotation_files`), anchor plate. Opened from File > Open Project, the
command line, drag and drop and Finder (exported file type); saved by Save Project As. The window
title shows the project's name. XML projects (`.gprojxml`) are also accepted.

- Commits: 80e0fa4d5 (2026-07-21); 9723c8170, 43bd77380 (2026-11-15); 7d5926d59 (2026-11-24).
- Files: `src/presentation/ProjectManifest.h/.cc` *(new)*, `src/gui/FileIOFeedback.h/.cc`,
  `src/gplates_main.cc`, `src/gui/GPlatesQApplication.h/.cc` (Finder open events),
  `src/presentation/ProjectSession.cc`, `src/presentation/SessionManagement.h/.cc`,
  `src/qt-widgets/ViewportWindow.cc`, `cmake/distribution/MacOSXBundleInfo.plist.in` (document
  and exported type for `.gplatesproj`), `src/presentation/CMakeLists.txt`.

### Quick Open Project (Cmd+Shift+O)
A searchable list of the project files in one chosen folder and its immediate subfolders; open
here or in a new window.

- Commit: 4726f98b1 (2026-11-27).
- Files: `src/qt-widgets/QuickOpenProjectDialog.h/.cc` *(new)*, `src/gui/FileIOFeedback.h/.cc`,
  `src/qt-widgets/ViewportWindow.h/.cc`, `src/qt-widgets/CMakeLists.txt`.

## Agent command channel
Each running instance watches `<AppDataLocation>/agent-commands/<pid>/command.json`; commands
`info`, `save_project_manifest`, `load_project_manifest`; results in `result.json`.

- Commits: 1feb57388 (2026-11-15); 7d5926d59 (2026-11-24).
- Files: `src/gui/AgentCommandServer.h/.cc` *(new)*, `src/qt-widgets/ViewportWindow.cc`,
  `src/gui/CMakeLists.txt`.
- **Opt-in and view commands** (2026-12-16): off by default (Window > Allow AI Agents to Control
  This Window); new commands `set_time`, `set_anchor`, `focus`, `get_view`, `reload`,
  `screenshot`, `link`. Commit 9ed5c5b4d. Files: `src/gui/AgentCommandServer.h/.cc`,
  `src/gui/AgentViewCommands.h/.cc` *(new)*, `src/gui/InstanceRegistry.h/.cc`.

## Several windows

### Linked windows
Window > Link Time Across Windows / Link View Across Windows keep the reconstruction time and the
camera in step across running instances. Commit 9ed5c5b4d (2026-12-16). Files:
`src/gui/LinkedWindows.h/.cc` *(new)*, `src/gui/InstanceRegistry.h/.cc`,
`src/qt-widgets/ViewportWindow.cc`.

### Instance registry, numbered windows, switching between instances
Each instance registers itself (`<AppDataLocation>/instances/<pid>.json`); window titles start
with `[N]`; keys 1-9 (and Option+1-9) raise the N-th instance (replacing GPlates' 1-9 canvas-tool
workflow tabs); Cmd+` cycles instances; the window title lists the loaded files when no project is
open.

- Commits: de65f7ef8, c7810dd0e, 170ba8b49 (2026-05-20); 3b31b2ce9 (2026-05-21); e7746073d
  (2026-07-21, crash fix on quit); c92a32c02 (2026-11-27).
- Files: `src/gui/InstanceRegistry.h/.cc` *(new)*, `src/gui/MacOSWindowUtils.h/.mm` *(new)*,
  `src/qt-widgets/ViewportWindow.h/.cc`, `src/qt-widgets/VisualLayersDialog.h/.cc`,
  `src/qt-widgets/CanvasToolBarDockWidget.cc`, `src/CMakeLists.txt` (AppKit),
  `src/gui/CMakeLists.txt`.

### Side panels
The Layers window became a docked panel; Layers, Feature Search and Absolute Frame Stats are tabs
of one right-hand column; panels resize in narrow (tiled) windows and their size is remembered.

- Commit: 7bb235db7 (2026-12-09).
- Files: `src/qt-widgets/DockLayout.h/.cc` *(new)*, `src/gui/Dialogs.cc`,
  `src/qt-widgets/ViewportWindow.h/.cc`, `src/qt-widgets/VisualLayersDialog.h/.cc`,
  `src/qt-widgets/ReconstructionViewWidget.cc`, `src/qt-widgets/FeatureSearchDock.cc`,
  `src/qt-widgets/AbsoluteFrameStatsDock.cc`, `src/qt-widgets/CMakeLists.txt`.

## Keyboard and fixes

- **Topology tool shortcuts**: `R` (Remove) works, Adjust Pole Estimate moved to `K`, `W` and
  Cmd+Return apply. Commit 945c3222f (2026-05-17). Files:
  `src/qt-widgets/CanvasToolBarDockWidgetUi.ui`, `src/qt-widgets/TopologyToolsWidget.h/.cc`.
- **Reconstruction time box**: Return and Escape leave the box. Commits 8b7598b78, 8e8d4f239
  (2026-11-27). Files: `src/qt-widgets/TimeControlWidget.h/.cc`,
  `src/qt-widgets/ReconstructionViewWidget.cc`.
- **`T` = Reconstruct to Time, Cmd+T = Split Feature** (swapped). Commit a8fb6a589 (2026-12-09).
  Files: `src/qt-widgets/ViewportWindowUi.ui`, `src/qt-widgets/CanvasToolBarDockWidgetUi.ui`.
- **Map projection switching**: forced map repaint; PROJ failures caught and logged. Commit
  ba97ba551 (2026-05-14). Files: `src/qt-widgets/GlobeAndMapWidget.cc`,
  `src/qt-widgets/MapCanvas.cc`.

- **Files changed on disk** (2026-12-16): loaded files edited outside the app reload
  automatically (or ask, if also edited in the app); saving over a file changed on disk asks
  first; "• " in the title while files are unsaved; File > Save All Changed Files (⌥⌘S); Redo
  also on ⇧⌘Z. Commits 41505e232, 699a11b70. Files: `src/gui/LoadedFileWatcher.h/.cc` *(new)*,
  `src/gui/FileIOFeedback.h/.cc`, `src/gui/UnsavedChangesTracker.h/.cc`,
  `src/qt-widgets/ViewportWindow.cc`, `src/gui/CMakeLists.txt`.
- **Command palette** (Cmd+Shift+P, 2026-12-16): run any menu action, canvas tool, layer toggle
  or Quick Open project by typing; "t 250", "a 701", "p 101". Commit 20ce595fd. Files:
  `src/qt-widgets/CommandPalette.h/.cc` *(new)*, `src/qt-widgets/FeatureSearchDock.h/.cc`,
  `src/qt-widgets/ViewportWindow.cc`, `src/qt-widgets/CMakeLists.txt`.
- **Rotation navigation** (2026-12-16): `[` / `]` step to the selected plate's pole times, `{` /
  `}` to topology hand-off ages (0.2 Ma on the older side); camera rotation moved to Cmd+[ /
  Cmd+]; the rotation windows follow the selected plate; a Rate column (°/Myr) in the sequence
  editor flags spikes. Commit 9ceda2986. Files: `src/gui/RotationNavigation.h/.cc`,
  `src/gui/StageRotationRates.h/.cc`, `src/qt-widgets/RotationNavigationActions.h/.cc` *(new)*,
  `src/qt-widgets/TotalReconstructionSequencesDialog.h/.cc`,
  `src/qt-widgets/TotalReconstructionPolesDialog.h/.cc`,
  `src/qt-widgets/EditTotalReconstructionSequenceWidget.h/.cc` and its `.ui`,
  `src/qt-widgets/ViewportWindowUi.ui`, `src/qt-widgets/ViewportWindow.cc`.

## Identity, build and release

- **Renamed VibePlates** (2026-12-16): window title, About box, application and settings names
  (preferences no longer shared with GPlates; GPlates' preferences copied once on first start),
  macOS bundle `VibePlates.app` with identifier `io.github.yebo-liu.VibePlates`, `.gplatesproj`
  type identifier `io.github.yebo-liu.vibeplates.gplatesproj`. Files: `src/gui/AppIdentity.h/.cc`
  *(new)*, `src/gui/GPlatesQApplication.cc`, `src/qt-widgets/ViewportWindow.cc`,
  `src/qt-widgets/AboutDialog.cc`, `src/qt-widgets/AboutDialogUi.ui`, `src/CMakeLists.txt`,
  `cmake/distribution/MacOSXBundleInfo.plist.in`, `cmake/modules/Install.cmake`,
  `cmake/modules/InstallSharedLibraryDependencies.cmake`, `src/file-io/StandaloneBundle.cc`,
  `src/gui/CMakeLists.txt`.
- **Release preparation** (2026-12-16): this file, `README.md` (VibePlates README; GPlates' README
  moved unchanged to `README-GPlates.md`), `AUTHORS.md` (VibePlates section), `CITATION.cff`
  *(new)*, `scripts/vibeplates/check_change_notices.py` *(new)*, change notices in the headers of
  modified files, Curtin University copyright lines in the fork's new files.
- **App icon**: a globe with a subduction zone. Commits 75485c0a6 (2026-04-06), 3d5ccd536
  (2026-12-05). Files: `cmake/distribution/gplates_desktop_icon.icns`, `gplates_desktop_icon.ico`,
  `src/qt-resources/GPlates-icon-160x160-opaque.png`, `cmake/distribution/app_icon/icon_1024.png`
  and `make_icon.py` *(new)*.
- **macOS bundle identifier**: a valid, stable identifier. Commit db1337a90 (2026-11-24),
  superseded by the rename above. File: `src/CMakeLists.txt`.
- **Building with current Homebrew**: Qt 5 headers searched before Homebrew's Qt 6. Commit
  45fedb320 (2026-12-09). File: `src/CMakeLists.txt`.
- **`.gitignore`**: `.DS_Store` and the icon build directory. Commit 0afc9f3eb (2026-05-05).
- **Developer notes**: `CLAUDE.md` (GPlates' short `CLAUDE.md` replaced by the fork's notes),
  updated with most of the commits above.

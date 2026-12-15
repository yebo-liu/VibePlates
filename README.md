# VibePlates

**An AI-built, agent-ready fork of GPlates.**

VibePlates is a fork of [GPlates](https://www.gplates.org/), the desktop application for the
interactive visualisation of plate tectonics. It was built largely with
[Claude Code](https://claude.com/claude-code), Anthropic's AI coding agent, and it is designed to
be driven by AI agents as well as by people: projects are plain JSON files that an agent can read
and write, and an agent can ask a running VibePlates window what it has loaded, or tell it to save
or load a project.

> **VibePlates is unofficial.** It is not made, endorsed or supported by the GPlates team. For
> GPlates itself go to [gplates.org](https://www.gplates.org/) and
> [github.com/GPlates/GPlates](https://github.com/GPlates/GPlates). The original GPlates README
> (documentation, branches, versioning) is kept, unchanged, in [README-GPlates.md](README-GPlates.md).

VibePlates is a research tool, written for building and checking full-plate reconstructions. It has
been built and used on macOS (Apple Silicon, Homebrew) only. It follows GPlates development: the
last merge of GPlates `main` was on 2026-12-09 (GPlates 2.6 pre-release, pyGPlates 1.1.0).
VibePlates changes only the GPlates desktop application; for pyGPlates use the official packages.

## What VibePlates adds

The full list, with the files each change touches, is in [CHANGES-VibePlates.md](CHANGES-VibePlates.md).

### Checking plate models

- **Kinematic consistency colouring.** A draw style that colours a plate red when it moves away
  from a convergent boundary it should be converging across (subduction zone, orogenic belt), and
  blue when it moves towards a divergent boundary it should be opening across (mid-ocean ridge,
  continental rift). Subduction zones use their `gpml:subductionPolarity` to find the overriding
  plate. The colours can be changed in the Draw Style dialog.
- **Absolute Frame Stats panel** (Window > Show Absolute Frame Stats). Live global diagnostics that
  update with every reconstruction: net lithospheric rotation (°/Myr) and surface RMS plate
  velocity (mm/yr). It can also draw each plate's Euler pole on the globe, and arrows showing which
  way to move an oceanic plate to reduce its subduction-rule violations.
- **True Polar Wander layer.** A layer (added by hand) that computes the inertia tensor of the
  connected continent layers and draws the rotation pole, the continental centre of mass and the
  TPW axis, on the globe and in map views.
- **Feature Search panel** (Cmd+F). Find features by type, name, plate ID, feature ID or
  description; clicking a result selects the feature and, if needed, moves to a time when it exists.

### Projects that people and agents can edit

- **Text projects (`.gplatesproj`).** A small JSON file that lists the data files to load, the layer
  order, each layer's rendering and draw style, which rotation files make up each reconstruction
  tree, and the anchor plate. Open one from File > Open Project, the command line, drag and drop,
  or a double-click in Finder; File > Save Project As writes every setting, so a saved project also
  documents the format. Classic `.gproj` projects still work.
- **Quick Open Project** (File menu, Cmd+Shift+O). A searchable list of the projects in one folder
  and its immediate subfolders; Return opens the project in this window, Cmd+Return in a new one.
- The window title shows the project's name.

### Agents driving a running VibePlates

Every running VibePlates watches a per-process command file. An agent (or a script) finds the
running instances, writes a JSON command such as `info`, `save_project_manifest` or
`load_project_manifest`, and reads the JSON result - no GUI automation. On macOS the files live in
`~/Library/Application Support/VibePlates/VibePlates/` (`instances/<pid>.json` and
`agent-commands/<pid>/`). The protocol is described in
[CLAUDE.md, *Agent command channel*](CLAUDE.md#agent-command-channel-drive-a-running-instance-from-the-cli)
and in the header of [src/gui/AgentCommandServer.h](src/gui/AgentCommandServer.h). A typical
workflow: the agent saves the user's project, edits the JSON, and loads it back.

### Several windows side by side

- Each running VibePlates is numbered: the window title starts with `[N]`. The keys 1-9 bring the
  N-th instance to the front, and Cmd+` cycles through instances.
- The Layers window is a panel docked on the right (Window > Show Layers). Layers, Feature Search
  and Absolute Frame Stats share one tabbed column, and panels can be resized even in narrow
  (tiled) windows; their width is remembered.

### Smaller changes

- `T` = Reconstruct to Time and Cmd+T = Split Feature (swapped from GPlates). Return or Escape in
  the reconstruction time box returns to the globe or map, so the number keys work again.
- The topology tools' `R` (Remove) shortcut works (Adjust Pole Estimate moved to `K`), and `W` or
  Cmd+Return applies a topology edit.
- When switching map projections, the map view always repaints, and a projection that PROJ
  rejects is reported in the log and leaves the previous projection in place.
- VibePlates keeps its own preferences, separate from an installed GPlates. On its first start it
  copies an existing GPlates user's preferences (recent sessions, draw styles and so on); the GPlates
  preferences are left untouched.
- Its own app icon.

## Building on macOS

VibePlates is built with Homebrew and Qt 5 (GPlates' own build instructions in `BUILD-*.md` use
conda; they still apply to the other platforms).

```sh
brew install cmake qt@5 qwt boost boost-python3 cgal gdal proj glew python@3.15
git clone https://github.com/yebo-liu/VibePlates.git && cd VibePlates
cmake -S . -B build -G "Unix Makefiles" -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_PREFIX_PATH=/opt/homebrew/opt/qt@5 -DQT_DIR=/opt/homebrew/opt/qt@5/lib/cmake/Qt5 \
  -DPython3_EXECUTABLE=/opt/homebrew/bin/python3.15 \
  -DQWT_INCLUDE_DIR=/opt/homebrew/opt/qwt/lib/qwt.framework/Headers \
  -DQWT_LIBRARY=/opt/homebrew/opt/qwt/lib/qwt.framework
make -C build -j8 gplates
open build/bin/VibePlates.app
```

Notes:

- The CMake target is still called `gplates`; the application it builds is
  `build/bin/VibePlates.app` (executable `VibePlates.app/Contents/MacOS/VibePlates`).
- `QT_DIR` pins Qt 5: GPlates' CMake prefers Qt 6 when it can find it, and Homebrew installs Qt 6
  as a dependency of other formulae.
- Python must be the version Homebrew's `boost-python3` is built for (its library is
  `libboost_python3XY.dylib`). If `boost-python3` moves to a newer Python, reconfigure with the
  matching interpreter
  (`cmake -U '_Python3_*' -U 'Python3_*' -DPython3_EXECUTABLE=/opt/homebrew/bin/python3.XY build`),
  otherwise VibePlates starts with "Python Initialization Failed".
- Homebrew's `qwt` is built against Qt 6. VibePlates links it anyway; it is only used by the
  kinematics graphs.

## Credits

VibePlates is GPlates with changes. GPlates is developed by
[an international team](https://www.gplates.org/contact/) of scientists and software developers
(see [AUTHORS.md](AUTHORS.md) and the [GPlates repository](https://github.com/GPlates/GPlates));
nearly all of the code in this repository is theirs.

VibePlates' changes were written by **Yebo Liu** (Curtin University), working with Claude Code.

### Citing

If you use VibePlates in published work, please cite GPlates:

> Müller, R. D., Cannon, J., Qin, X., Watson, R. J., Gurnis, M., Williams, S., Pfaffelmoser, T., Seton, M., Russell, S. H. J. ,Zahirovic S. (2018). [GPlates: Building a virtual Earth through deep time.](https://doi.org/10.1029/2018GC007584) Geochemistry, Geophysics, Geosystems, 19, 2243-2261.

> Mather, B. R., Müller, R. D., Zahirovic, S., Cannon, J., Chin, M., Ilano, L., Wright, N. M., Alfonso, C., Williams, S., Tetley, M., Merdith, A. (2023) [Deep time spatio-temporal data analysis using pyGPlates with PlateTectonicTools and GPlately.](https://doi.org/10.1002/gdj3.185) Geoscience Data Journal, 00, 1-8.

To cite VibePlates itself, use [CITATION.cff](CITATION.cff) (GitHub's "Cite this repository").

## Licence and copyright

VibePlates, like GPlates, is free software: you can redistribute it and/or modify it under the
terms of the GNU General Public License, **version 2**, as published by the Free Software
Foundation (see [COPYING](COPYING)). It comes with NO WARRANTY.

- The changes VibePlates makes to GPlates: Copyright (C) 2026 Curtin University.
- GPlates: Copyright (C) 2003-2026 The University of Sydney, Australia; Copyright (C) 2004-2026
  California Institute of Technology; Copyright (C) 2007-2026 The Geological Survey of Norway; and
  the other holders named in [AUTHORS.md](AUTHORS.md) and in the source files.

Each GPlates file that VibePlates modified says so in its header ("Modified for VibePlates ...");
files without a header comment are covered by [CHANGES-VibePlates.md](CHANGES-VibePlates.md).
`scripts/vibeplates/check_change_notices.py` lists modified files that still lack the notice.

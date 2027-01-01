<div align="center">

<img src="cmake/distribution/app_icon/icon_1024.png" width="140" alt="VibePlates icon: a globe split into its tectonic plates">

# VibePlates

**An AI-built, agent-ready fork of GPlates for building and checking plate reconstructions.**

[![Licence: GPL v2](https://img.shields.io/badge/licence-GPL%20v2-blue.svg)](COPYING)
![Platform: macOS](https://img.shields.io/badge/platform-macOS%20(Apple%20Silicon)-lightgrey.svg)
![Based on GPlates 2.6](https://img.shields.io/badge/based%20on-GPlates%202.6-orange.svg)

</div>

<p align="center"><img src="docs/images/vibeplates-demo.gif" width="900" alt="VibePlates in 26 seconds: two plate models compared in linked windows, the command palette switching on plate velocities, South America moved and the overlaps this causes listed, plate-motion statistics charted through time, a model tested with palaeomagnetic poles, and an AI agent building the missing Nazca plate"></p>

<p align="center"><sub>Plate models: <a href="https://doi.org/10.5194/se-13-1127-2022">Müller et al. (2022)</a> (<a href="https://doi.org/10.5281/zenodo.13636799">files</a>) and <a href="https://doi.org/10.1016/j.gsf.2024.101922">Cao et al. (2024)</a> (<a href="https://doi.org/10.5281/zenodo.13628813">files</a>), CC BY 4.0. South America was moved and the Nazca plate removed for the demonstration, and the poles are made up.</sub></p>

**[Download for macOS](https://github.com/yebo-liu/VibePlates/releases/latest)** (Apple Silicon, macOS 11 or later) ·
[Build from source](#build-from-source-macos-homebrew) · [What it adds](#what-vibeplates-adds-to-gplates) ·
[For AI agents](docs/vibeplates/agent-control.md)

VibePlates is a fork of [GPlates](https://www.gplates.org/), the desktop application for the
interactive visualisation of plate tectonics. It adds tools for finding what is wrong with a plate
model (failed topologies, gaps and overlaps, rotation-file problems, kinematic rule violations,
paleomagnetic misfits), live global diagnostics, and a workspace built for several models side by
side.

It is also built *for* AI agents and largely *by* one:

- **For agents.** Projects are short JSON files (`.vproj`) that an agent can read and write, and an
  agent can ask a running VibePlates window what it has loaded, move it in time, check the model
  and take screenshots - without GUI automation, and only if you allow it.
- **By an agent.** The changes were written with [Claude Code](https://claude.com/claude-code),
  Anthropic's AI coding agent, directed and tested by a plate-tectonics researcher.

> [!IMPORTANT]
> **VibePlates is unofficial.** It is not made, endorsed or supported by the GPlates team. For
> GPlates itself go to [gplates.org](https://www.gplates.org/) and
> [github.com/GPlates/GPlates](https://github.com/GPlates/GPlates). The original GPlates README is
> kept, unchanged, in [README-GPlates.md](README-GPlates.md).

## Status

- **Research software.** Written for building and checking full-plate reconstructions. It has no test
  suite of its own beyond GPlates' and comes with no warranty. Keep your data under version control.
- **macOS only, for now.** Built and used on Apple Silicon. The code is GPlates' cross-platform
  C++/Qt, so other platforms may well build, but nobody has tried.
- **Follows GPlates.** GPlates `main` is merged in regularly; the last merge was on 2026-12-09
  (GPlates 2.6 pre-release, pyGPlates 1.1.0). Only the desktop application changes - for
  pyGPlates use the official packages.
- **Compatible.** Everything GPlates does still works the same way, apart from a few changed
  shortcuts (see *Keyboard*). GPlates' file formats, including `.gproj` projects, are unchanged.

## What VibePlates adds to GPlates

The full list, with the commits and files of each change, is in
[CHANGES-VibePlates.md](CHANGES-VibePlates.md).

| | GPlates | VibePlates |
|---|---|---|
| Finding problems in a model | by eye, and messages in the log | Problems panel: failed topologies, gaps and overlaps, rotation-file problems, kinematic rule violations, paleomagnetic misfits |
| Comparing versions of a model | - | What is new, fixed or moved since a git commit or another project |
| Moving a plate | pole by pole | Adjust Rotation: type a move, see its effects, then keep or cancel it |
| Saved `.gpml` and `.rot` files | written anew | Only the edited features and lines change |
| Kinematics | graphs for one point (Kinematics tool) | also kinematic consistency colouring, boundary kinematics on click, plate and velocity under the mouse |
| Global frame diagnostics | net rotation export | Live panel: net rotation, RMS velocity, trench migration, spreading rate, with time-sweep charts |
| Paleomagnetic poles | drawn as VGPs | Pole Fit panel: misfit of every pole to the model, APWPs, paleolatitude probe |
| Projects | `.gproj` (XML object dump) | also `.vproj`: short JSON that people and AI agents can read and edit; Quick Open |
| AI agents | - | An agent can inspect and drive a running window (opt-in) |
| Several windows | independent | Numbered `[N/M]`, switch with 1-9, time and view linked across chosen windows |
| Panels and dialogs | mostly separate windows | Tabs of one right-hand column (works with tiling window managers) |
| Files edited outside the app | reloaded by hand | Reloaded automatically; unsaved files marked in the title |

<p align="center"><img src="docs/images/vibeplates.png" width="900" alt="The VibePlates window: a globe with continents, plates and plate boundaries at 100 Ma, the geological timeline above it, and live plate-motion statistics on the right"></p>

<p align="center"><sub>100 Ma in the plate model of <a href="https://doi.org/10.5194/se-13-1127-2022">Müller et al. (2022)</a>, in VibePlates. Model files: <a href="https://doi.org/10.5281/zenodo.13636799">Zenodo</a>, CC BY 4.0.</sub></p>

## Getting started

### Download (macOS)

1. Get `VibePlates-1.0.0-macOS-arm64.dmg` from the
   [latest release](https://github.com/yebo-liu/VibePlates/releases/latest), open it and drag VibePlates to
   Applications. It has everything it needs inside.
2. The first time, macOS says that it cannot check the app, because it is not signed with a paid Apple
   developer account. Close the message, open System Settings > Privacy & Security, scroll down and click
   **Open Anyway** ([Apple's instructions](https://support.apple.com/en-au/102445)).

If you would rather not do that, build it yourself:

### Build from source (macOS, Homebrew)

VibePlates is built with Homebrew and Qt 6. GPlates' own build instructions (`BUILD-*.md`) use
conda; they still apply to the other platforms. Use `git clone`, not GitHub's ZIP download: the build
reads the GPlates version from the git history.

```sh
brew install cmake qtbase qtsvg qwt boost boost-python3 cgal gdal proj glew python@3.15
git clone https://github.com/yebo-liu/VibePlates.git && cd VibePlates
cmake -S . -B build -G "Unix Makefiles" -DCMAKE_BUILD_TYPE=Release \
  -DQT_DIR=/opt/homebrew/lib/cmake/Qt6 \
  -DPython3_EXECUTABLE=/opt/homebrew/bin/python3.15 \
  -DQWT_INCLUDE_DIR=/opt/homebrew/opt/qwt/lib/qwt.framework/Headers \
  -DQWT_LIBRARY=/opt/homebrew/opt/qwt/lib/qwt.framework
cmake --build build --target gplates -j8
open build/bin/VibePlates.app
```

Notes:

- The CMake target is still called `gplates`; the application it builds is
  `build/bin/VibePlates.app`.
- Python must be the version Homebrew's `boost-python3` is built for (its library is
  `libboost_python3XY.dylib`). If `boost-python3` moves to a newer Python, reconfigure with the
  matching interpreter
  (`cmake -U '_Python3_*' -U 'Python3_*' -DPython3_EXECUTABLE=/opt/homebrew/bin/python3.XY build`),
  otherwise VibePlates starts with "Python Initialization Failed".
- If VibePlates stops starting after a `brew upgrade` ("Library not loaded" in the crash report),
  a Homebrew package was left half-upgraded; running `brew upgrade` again usually fixes it.
- `scripts/vibeplates/package_macos.sh <work folder>` makes the disk image for the downloadable app.
- Qt 5.15 also works, but then Qwt has to be built for Qt 5 too (Homebrew's `qwt` uses Qt 6); see
  *Build* in [CLAUDE.md](CLAUDE.md).

### Open a plate model

VibePlates opens anything GPlates opens: feature collections (`.gpml`, `.gpmlz`, shapefiles,
GeoJSON, ...), rotation files (`.rot`, `.grot`) and `.gproj` projects. Published plate models are
available from [EarthByte](https://www.earthbyte.org/) and through
[GPlately's plate model manager](https://github.com/GPlates/plate-model-manager).

Once the files are loaded and styled, File > Save Project As > *VibePlates project* writes a
`.vproj` you can reopen, keep under version control or hand to an agent. A small one looks like
this (paths are relative to the project file):

```json
{
  "format": "vibeplates-project",
  "version": 1,
  "description": "My plate model, rigid plates only",
  "anchor_plate_id": 0,
  "files": [
    "MyModel/rotations.rot",
    "MyModel/plate_boundaries.gpml",
    "MyModel/coastlines.shp"
  ],
  "layers": [
    {"file": "coastlines.shp", "type": "RECONSTRUCT", "style": "PlateId"}
  ]
}
```

A saved project lists every setting VibePlates understands for each layer, so the easiest way to
learn the format is to save one and read it. The whole format is described in
[docs/vibeplates/project-format.md](docs/vibeplates/project-format.md).

## Features in detail

### Checking plate models

- **Problems panel** (Window > Show Problems, Cmd+Shift+M). A list of what is wrong with the
  loaded model at the current time: topologies that did not resolve (and why), gaps and overlaps
  between plate polygons, boundary lines that do not meet (bridged by a straight jump, even where no
  gap shows), rotation-file problems (crossover mismatches, stage rates above
  2.5 °/Myr, long-path poles, plates drawn unrotated, bad sequences), continental crust on a plate
  it does not move with, kinematic rule violations, and paleomagnetic poles the model misses.
  Click a problem (or press F8 / Shift+F8 for the next / previous) to go to its time, place and
  feature. Scan...
  checks a whole time range. View > Show Gaps and Overlaps draws gaps (red) and overlaps (orange)
  on the globe.
- **Adjust Rotation** (Reconstruction menu). Move a plate at one age by typing degrees north, east or
  clockwise, or a total pole, and watch the plates, stage rates, paleomagnetic misfits and boundary
  problems follow. Keep it, or cancel and everything is where it was.
- **Saved views** (View > Saved Views). Give a time, position and zoom a name and come back to it from the menu or
  the command palette; `.vproj` projects keep them.
- **Readable diffs.** Saving a `.gpml` or `.rot` file changes only the features, properties and rotation lines that
  you edited, not the layout of the whole file.
- **Compare with a baseline** (View > Compare with a Baseline). Compare the loaded model with its
  files in a git commit, with another project, or with the model as it was before you started
  editing. The Problems panel then lists what is new and what is fixed, which areas are on another
  plate, which plates have another rotation, and which boundary lines were added, removed or moved.
- **Kinematic consistency colouring.** A draw style that colours a plate red when it moves away
  from a convergent boundary it should be converging across (subduction zone, orogenic belt), and
  blue when it moves towards a divergent boundary it should be opening across (mid-ocean ridge,
  continental rift). Subduction zones use their `gpml:subductionPolarity` to find the overriding
  plate. Optional extra rules: ridge obliquity, transform faults not parallel to the relative
  motion, plate speed, and absolute-flow subduction, each with its own switch, limit and colour.
- **Plate velocities in one step** (View > Show Plate Velocity Field). Velocity arrows of all the
  topological plates over the whole globe - no velocity domain files to generate and load.
- **Boundary kinematics and hover readout.** The view bar shows the plate under the mouse, its
  velocity and the value of any visible raster. Clicking a plate boundary shows its convergence
  rate and obliquity, the plates on both sides and, for a subduction zone, the overriding plate
  and whether the trench advances or retreats.
- **Absolute Frame Stats panel** (Window > Show Absolute Frame Stats). Live global diagnostics
  that update with every reconstruction: net lithospheric rotation, surface RMS plate velocity,
  trench-orthogonal migration, median spreading rate, and subduction and ridge lengths. A time
  sweep charts them all over a time range (Export CSV). It can also draw each plate's Euler pole,
  and arrows showing which way to move an oceanic plate to reduce its subduction-rule violations.
- **Pole Fit panel** (Window > Show Pole Fit). The misfit of every loaded paleomagnetic pole to
  the model in the current reference frame, in degrees and in multiples of A95, colour-coded and
  sortable; a plate's model apparent polar wander path with its poles and A95 circles; and a
  paleolatitude probe.
- **True Polar Wander layer.** A layer (added by hand) that computes the inertia tensor of the
  connected continent layers and draws the rotation pole, the continental centre of mass and the
  TPW axis.
- **Feature Search panel** (Cmd+F). Find features by type, name, plate ID, feature ID or
  description; clicking a result selects the feature and, if needed, moves to a time when it
  exists.

### Moving through time and rotations

- **Timeline** under the time bar (View > Show Timeline): the geological timescale in ICS colours;
  click or drag to set the time. Ticks mark the selected plate's pole times and its topology
  hand-off ages.
- **Rotation navigation.** `[` and `]` step to the selected plate's pole times, `{` and `}` to its
  topology hand-off ages. The rotation windows follow the selected plate, and a Rate column
  (°/Myr) in the rotation sequence editor flags spikes. The sequence editor no longer blocks the
  rest of the window, so you can change the time while editing.
- **Command palette** (Cmd+Shift+P). Run any menu command, tool, layer toggle or project by typing
  part of its name. `t 250` goes to 250 Ma, `a 701` sets the anchor plate, `p 101` finds plate 101.

### Projects that people and agents can edit

- **Text projects (`.vproj`).** A small JSON file that lists the data files to load, the layer
  order, each layer's rendering and draw style, which rotation files make up each reconstruction
  tree, and the anchor plate. Open one from File > Open Project, the command line, drag and drop,
  or a double-click in Finder; File > Save Project As writes every setting, so a saved project also
  documents the format. Classic `.gproj` projects still work.
- **Quick Open Project** (Cmd+Shift+O). A searchable list of the projects in one folder and its
  immediate subfolders; Return opens the project in this window, Cmd+Return in a new one.
- **Files changed on disk.** A loaded file that another program changes is reloaded automatically
  (VibePlates asks first if you have also edited it). The window title shows "•" while files are
  unsaved, and File > Save All Changed Files (Option+Cmd+S) saves them all.
- The window title shows the project's name.

### AI agents driving a running VibePlates

Window > Allow AI Agents to Control This Window (off by default) lets an agent or a script talk to
that window through files, without GUI automation. The agent finds the running windows, writes a
JSON command and reads the JSON result. Commands report what is loaded (`info`), save or load a
`.vproj` project, set the time, anchor plate, projection and view (`set_time`, `set_anchor`,
`set_projection`, `focus`, `get_view`), reload files, take a screenshot, link windows, list the
problems the Problems panel finds and hand the user a review list, and report the pole fit. On
macOS the files live in `~/Library/Application Support/VibePlates/VibePlates/`. The protocol and
all commands are described in [docs/vibeplates/agent-control.md](docs/vibeplates/agent-control.md). A typical
workflow: the agent saves the user's project, edits the JSON, and loads it back.

Agents can also work in the window itself, the way agent browsers do: a snapshot lists the plates
in view with short handles (`@P3`, `@S12`), their boundary sections and the plates on each side;
the agent then builds or edits plate polygons through the Build/Edit Topology tools by handle while
you watch. A bar says what the agent is doing (with Stop and Take Over), an agent cursor marks the
place, and when it needs you it hands control over and waits.

### Several windows side by side

- **Numbered windows.** Each window's title starts with `[N/M]` (window N of M running). The keys
  1-9 bring window N to the front, and Cmd+` cycles through them.
- **Linked windows.** Window > Link Windows... opens a small window with a Time and a View check
  box for each running window (and for all windows, including ones opened later). Linked windows
  keep the same reconstruction time, or the same whole view (projection, central meridian, centre,
  globe orientation or map rotation, and zoom). Each window keeps its own layers, so you can compare
  two models at the same time and place.
- **One panel column instead of floating windows.** Layers, the Task Panel (as the Feature tab),
  Feature Search, Absolute Frame Stats, Problems and Pole Fit are tabs of one right-hand column,
  and so are the Style, Rotations, Poles, Properties, Files, Log and Animate dialogs. A tiling
  window manager no longer gets extra windows. Panels can be resized even in narrow windows, and
  their width is remembered. The bottom Clicked / Topology Sections panel opens only when needed.

### Keyboard

- `T` = Reconstruct to Time and Cmd+T = Split Feature (swapped from GPlates).
- `1`-`9` switch between windows instead of choosing a tool workflow tab (tools keep their letter
  shortcuts). Return or Escape in the reconstruction time box returns to the globe or map, so the
  number keys work again.
- `[` / `]` and `{` / `}` step through rotations (see above); rotating the camera moved to
  Cmd+[ / Cmd+].
- The topology tools' `R` (Remove) works (Adjust Pole Estimate moved to `K`), and `W` or
  Cmd+Return applies a topology edit. Redo is also Shift+Cmd+Z.

### Smaller changes

- When switching map projections, the map view always repaints, and a projection that PROJ
  rejects is reported in the log and leaves the previous projection in place. With PROJ 9.9, points
  at some latitudes of the Robinson map no longer count as off the map (PROJ's inverse is a few
  metres out there).
- VibePlates keeps its own preferences, separate from an installed GPlates. On its first start it
  copies an existing GPlates user's preferences (recent sessions, draw styles and so on); the GPlates
  preferences are left untouched.
- Its own app icon: a globe split into (made-up) tectonic plates.

## Feedback

VibePlates is a one-person research project. Bug reports and suggestions are welcome as
[GitHub issues](https://github.com/yebo-liu/VibePlates/issues) - please say which model you were
using and, if you can, attach a small `.vproj` that shows the problem. Problems that also happen
in GPlates belong with [the GPlates team](https://github.com/GPlates/GPlates/issues).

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

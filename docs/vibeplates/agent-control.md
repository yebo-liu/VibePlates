# Controlling a running VibePlates from a script or an AI agent

A script or an AI agent can ask a running VibePlates window what it has loaded, change the time and view,
check the model, edit topologies and take screenshots, without simulating mouse clicks. It works through
files: write a JSON command, read the JSON result.

**It is off by default.** Turn it on for a window with Window > Allow AI Agents to Control This Window. The
setting is remembered.

The files are in VibePlates' data folder, on macOS
`~/Library/Application Support/VibePlates/VibePlates/` (`<data>` below).

## 1. Find the window

Every running window has a file `<data>/instances/<pid>.json` with its `pid`, `started_at`, `project_path` and
`agent_channel` (`true` if agents are allowed). A crashed window can leave its file behind, so check that the
process exists. Sorted by `started_at`, the files are in the order of the `[N/M]` numbers in the window titles.

## 2. Send a command

Write the command to `<data>/agent-commands/<pid>/command.json`. Write it to a temporary file in the same
folder and rename it, so that VibePlates never reads half a command. Paths must be absolute.

```json
{"id": "any-unique-text", "command": "set_time", "time": 120}
```

## 3. Read the result

Read `<data>/agent-commands/<pid>/result.json` until its `id` is the one you sent. It has `ok`, `error`,
`warnings` and the values of the command.

```python
import json, os, time, uuid

def send(pid, command, **arguments):
    folder = os.path.expanduser(
        f"~/Library/Application Support/VibePlates/VibePlates/agent-commands/{pid}")
    request = {"id": uuid.uuid4().hex, "command": command, **arguments}
    with open(f"{folder}/command.tmp", "w") as f:
        json.dump(request, f)
    os.rename(f"{folder}/command.tmp", f"{folder}/command.json")
    while True:
        try:
            with open(f"{folder}/result.json") as f:
                result = json.load(f)
            if result.get("id") == request["id"]:
                return result
        except (FileNotFoundError, json.JSONDecodeError):
            pass
        time.sleep(0.05)
```

## Commands

`?` marks optional arguments. Handles (`@P3`) are explained under *Editing topologies*.

### Session and files

| Command | Arguments | Does |
|---|---|---|
| `info` | | Files, number of layers, reconstruction trees, time, anchor plate, project and view |
| `save_project_manifest` | `path`, `make_current?` | Saves a [`.vproj`](project-format.md). With `make_current` the window then belongs to that project, as with Save Project As. |
| `load_project_manifest` | `path` | Opens a `.vproj`. **Replaces the current session**: only do this when the user asked for it. |
| `reload` | `path` or `all`, `force?` | Reloads files from disk; files with unsaved changes are skipped unless `force` |
| `save` | `path`, `copy_to?`, or `all` | Saves a loaded feature file, or a copy of it. Refuses if the file changed on disk since it was loaded. |

### Time and view

| Command | Arguments | Does |
|---|---|---|
| `set_time` | `time` | Ma |
| `set_anchor` | `plate_id` | Anchored plate |
| `get_view` | | Time, anchor, projection, centre, zoom, viewport size, selected feature |
| `focus` | `feature_id`, `plate_id`, or `lat` and `lon`; `zoom?` | Centres the view. Finds only what is drawn. |
| `set_projection` | `projection` | `orthographic` (the globe), `rectangular`, `mercator`, `mollweide`, `robinson` |
| `screenshot` | `path` (.png), `width?`, `height?` | Draws the globe or map to a file |
| `views` | `action` (`list`, `save`, `show`, `delete`), `name` | Saved views |
| `link` | `time?`, `view?`, `windows?`, `pids?`, `dialog?` | Links the time or the view of several windows |
| `plate_velocities` | `show?` | The velocity field |

### Checking the model

| Command | Arguments | Does |
|---|---|---|
| `get_issues` | `begin?`, `end?`, `step?`, `provider?`, `grid_spacing?`, `show_overlay?` | What the Problems panel finds, now or over a time range |
| `load_review_list` | `path`, `show?` | Gives the user a list to accept or reject in the Problems panel, see below |
| `baseline` | `action` (`commit`, `project`, `now`, `compare`, `clear`), `revision?`, `path?`, `time?` or `times?`, `show?`, `show_old_lines?` | Compares the model with another version of it. The list is `get_issues` with provider `Baseline`. |
| `pole_fit` | `show`, `plate_id`, `either_pole`, `apwp`, `paleo_positions`, `max_age`, `step`, `select`, `probe`, `screenshot`, `window_screenshot` | The Pole Fit panel |
| `benchmark` | `from`, `to`, `step?`, `paint?` | Time taken per time step |

A review list is JSON, or CSV with the same columns:

```json
{"title": "Possible problems", "items": [
  {"id": "1", "title": "Gap south of Africa", "note": "About 300 km wide", "time": 90, "lat": -45, "lon": 20,
   "severity": "warning"}]}
```

`feature_id` and `plate_id` are optional. The user's answers are written to `<list>.verdicts.json`.

### Editing rotations

`adjust_rotation` is the Adjust Rotation panel: `action` is `start`, `set`, `state`, `keep`, `cancel` or `undo`.
`start` needs `plate_id` (and `time?`). `set` takes `north`, `east` and `clockwise` in degrees, or `pole`
(`{"lat", "lon", "angle"}`), and answers when the boundary checks are done. `scope` is `this_age` or
`this_age_and_older`.

### Editing topologies

`snapshot` (`scope?`: `"all"` for more than what is in view) describes the plates as text and as JSON: each plate
with its boundary sections in order, each section with the plates on both sides, and the topologies that did not
resolve. Plates, networks and sections get short handles - `@P3`, `@N1`, `@S12` - that keep their meaning while
the window is open. Every command that takes a feature accepts a handle or a feature ID.

`topology` then works GPlates' own Build and Edit Topology tools, so the user sees every step:

| `action` | Arguments |
|---|---|
| `build` | `type`: `boundary`, `network` or `line` |
| `edit` | `topology` |
| `add` | `sections`, `at?`, `interior?` |
| `remove` | `index` or `section` |
| `state` | |
| `apply` | Keeps an edit |
| `create` | Makes what was built: `name?`, `plate_id?`, `begin?`, `end?`, `feature_type?`, `file?` |
| `cancel` | |

Topology edits cannot be undone. Save a copy first, or work on a model that is under version control.

### Working with the user

| Command | Arguments | Does |
|---|---|---|
| `say` | `text`, `lat?`, `lon?` | Shows a message in a bar at the top, and the agent's cursor on the globe |
| `hand_off` | `message` | Gives control to the user, with a button to hand it back |
| `control` | | Who has control: `agent` or `user` |
| `agent_done` | | Hides the bar and the cursor |

The bar has Stop and Take Over buttons. While the user has control, editing commands fail and say so; commands
that only look keep working.

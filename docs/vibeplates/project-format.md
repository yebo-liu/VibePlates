# VibePlates projects (`.vproj`)

A `.vproj` file is a VibePlates project written as plain JSON: which data files to load, the order of the
layers, how each layer is drawn, the anchor plate and a list of saved views. It is short enough to write by
hand, to compare with `git diff`, and for an AI agent to edit. GPlates' own `.gproj` projects also work in
VibePlates, but they are dumps of the program's internal state and are not meant to be edited.

- **Open**: File > Open Project, drag and drop, a double-click in Finder, or the command line.
- **Save**: File > Save Project As, type *VibePlates project*. A saved project lists every setting
  VibePlates understands for each layer (apart from a draw style that is still the default one), so saving one
  is the easiest way to learn the format.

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
    {"file": "plate_boundaries.gpml", "type": "TOPOLOGY_GEOMETRY_RESOLVER", "fill_polygons": true, "fill_opacity": 0.3},
    {"file": "coastlines.shp", "type": "RECONSTRUCT", "style": "PlateId"}
  ],
  "views": [
    {"name": "Atlantic opening", "time": 120, "lat": 10, "lon": -30, "zoom": 150}
  ]
}
```

## How a project is loaded

The files are loaded as usual, which creates their layers; the project then arranges and styles those layers.
Opening a project replaces the current session, which is first saved to the recent sessions. The
reconstruction time is not part of a project and stays as it was.

If the file cannot be read, is not JSON or has another `format`, nothing happens to the current session.
Everything else - a missing data file, a layer entry that matches nothing, an unknown key or value - is a
warning: the rest is loaded, and one dialog lists the warnings with the valid alternatives.

## Top-level keys

| Key | Meaning |
|---|---|
| `format` | `"vibeplates-project"`. **Required.** |
| `version` | `1` |
| `description` | Free text |
| `anchor_plate_id` | Anchored plate, a whole number. `0` if left out. |
| `plate_velocities` | `true` shows the velocity field (View > Show Plate Velocity Field) |
| `files` | The data files. Relative paths start from the project file's folder; absolute paths and `~/` also work. |
| `layers` | The layers, in the order of the Layers panel: **the first is drawn on top** |
| `views` | Saved views (View > Saved Views) |

## Layers

An entry belongs to the layer with the same `file` and `type`. Layers without a file (for example True Polar
Wander) are matched by `name`. Listed layers go on top, in the order of the list; layers that are not listed
stay below in their own order.

| Key | Meaning |
|---|---|
| `file` | Path as in `files`, or just the file name |
| `type` | One of the types below |
| `name` | Custom layer name |
| `visible` | Drawn or not (the eye icon) |
| `enabled` | Layer active or not |
| `style` | Draw style, see below |

| `type` | Extra keys |
|---|---|
| `RECONSTRUCT` | `fill_polygons`, `fill_polylines`, `fill_opacity`, `fill_intensity`, `vgp_visibility_setting` (`ALWAYS_VISIBLE`, `TIME_WINDOW`, `DELTA_T_AROUND_AGE`), `vgp_earliest_time`, `vgp_latest_time`, `vgp_delta_t`, `vgp_draw_circular_error` |
| `TOPOLOGY_GEOMETRY_RESOLVER` | `fill_polygons`, `fill_opacity`, `fill_intensity` |
| `TOPOLOGY_NETWORK_RESOLVER` | `fill_rigid_blocks`, `fill_opacity`, `fill_intensity`, `show_segment_velocity`, `triangulation_colour_mode` (`DRAW_STYLE`, `DILATATION_STRAIN_RATE`, `SECOND_INVARIANT_STRAIN_RATE`, `STRAIN_RATE_STYLE`), `triangulation_draw_mode` (`NONE`, `MESH`, `FILL`) |
| `VELOCITY_FIELD_CALCULATOR` | `arrow_body_scale`, `arrowhead_scale`, `arrow_spacing` |
| `RASTER` | `opacity`, `intensity`, `surface_relief_scale` |
| `TRUE_POLAR_WANDER` | `pole_point_size`, `axis_line_width` |
| `RECONSTRUCTION` | `rotation_files`, `default_reconstruction_tree` |

**Models with several rotation files** need one `RECONSTRUCTION` entry that lists them all. Otherwise each
file gets a reconstruction tree of its own, and only the last one is used:

```json
{"file": "MyModel/rotations_0-250.rot", "type": "RECONSTRUCTION",
 "rotation_files": ["MyModel/rotations_0-250.rot", "MyModel/rotations_250-540.rot"],
 "default_reconstruction_tree": true}
```

### Draw styles

`style` is `"Category"`, `"Category/StyleName"`, or an object:

```json
{"category": "PlateId", "name": "Default", "config": {}}
```

The names are those of the Draw Style dialog. An unknown style is a warning, and the layer keeps its default.

## Saved views

| Key | Meaning |
|---|---|
| `name` | **Required.** Shown in the menu |
| `time` | Reconstruction time in Ma |
| `anchor_plate_id` | Anchored plate |
| `projection` | `orthographic` (the globe), `rectangular`, `mercator`, `mollweide` or `robinson` |
| `lat`, `lon` | Centre of the view |
| `zoom` | Per cent |
| `rotation` | Rotation about the centre, in degrees |
| `central_meridian` | Central meridian of a map |

Besides the name, a view needs at least one of the others; what it leaves out stays as it is.

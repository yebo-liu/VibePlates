# GPlates Development Notes

## Project Overview
GPlates is an open-source plate tectonics reconstruction and visualization application.
- Language: C++14, Qt5, OpenGL
- Build system: CMake 3.16+
- Key dependencies: Qt5 (5.6+), Boost (1.69+), CGAL, GDAL (2.0+), PROJ, GLEW, Qwt, ZLIB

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
ColourScheme (abstract) -> GenericColourScheme<PropertyExtractor>
  -> PropertyExtractor extracts property from ReconstructionGeometry
  -> ColourPalette<T> maps property value to Colour
  -> ColourProxy wraps deferred color resolution
  -> GlobeRenderedGeometryLayerPainter applies colors at render time
```
- Categories: PLATE_ID, SINGLE_COLOUR, FEATURE_AGE, FEATURE_TYPE (enum in ColourSchemeContainer)
- UI: ColouringDialog (src/qt-widgets/ColouringDialog.h)
- Delegator: ColourSchemeDelegator manages active scheme per feature collection
- Key files: src/gui/ColourScheme.h, ColourSchemeContainer.h, ColourSchemeDelegator.h, ColourProxy.h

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
- Integrated into `ColourSchemeContainer` as category `KINEMATIC_CONSISTENCY`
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
- Velocity finite-difference: 1 Myr, `T_PLUS_DELTA_T_TO_T` (matches PlateBoundaryStats).
- Files: `src/app-logic/AbsoluteFrameStats.h/.cc`, `src/qt-widgets/AbsoluteFrameStatsDock.h/.cc`.
- Cache: per-`(reconstruction_time, anchor_plate_id)` in the dock; re-entrancy guard.
- UI: hidden by default. View → "Show Absolute Frame Stats". Docks right.
- Phase 2 will add trench-orthogonal absolute migration (TM⊥) over `gpml:SubductionZone`
  sub-segments and median spreading rate over `gpml:MidOceanRidge` sub-segments.

## Conventions
- Smart pointers: GPlatesUtils::non_null_intrusive_ptr extensively used
- Visitor pattern: RenderedGeometryVisitor, ReconstructionGeometryVisitor, FeatureVisitor
- Qt signals/slots for inter-layer communication
- Boost.Optional for nullable returns

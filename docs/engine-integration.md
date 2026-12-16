# Vortex Editor — Engine Integration

**Status:** CPU and optional GPU preview integrated

**Authority:** VORTEX-ARCH-001

## Current regional path

ARCH-022 established the base revision in `VORTEX_ENGINE_REVISION`. The current editor uses a locally extended installed SDK. [Build instructions](../README.md#local-editor-and-engine-pairing) give the tested source fingerprint. Pass `VORTEX_EDITOR_EXPECT_FINGERPRINT` to enforce it. The historical revision notes below describe their respective integration stages.

- The SDL observer records device identity and pinch increments. The Dear ImGui backend delivers wheel deltas once. The viewport gates navigation and the same picking query drives hover and selection. Input profiles and walking preferences use the workspace handler. [Controls and v7](authoring.md) describe their scope.
- `authoring::Drawing` retains one canonical network and separately shared panel state. Faces store absolute ranges and default trims. A panel maps the directed left and right sides to material numbers. The editor uses Vortex Core incidence and the existing subdivision and contact operations. It retains per-face associations when a loop reverses and when fragments are split. Conflicting merges require donors. Derived supports and collinear runs remain transient.
- `WallEditor` publishes immutable before/after snapshots with stable selections. A height draft advances the space revision for live preview. Only commit creates history. Undo, redo, document reset and cancelled previews invalidate the corresponding snapshots. Plane material edits leave the XY network and collision data intact. Panel and trim edits rebind vertical geometry without subdivision. Catalog changes retire GPU material sources, mask changes reclassify runs, and sprite changes rebuild instances. Selection and 2D camera changes leave GPU resources resident.
- `Elevations::rebuild` binds ordered ranges and directed sides. With all spaces at 0–64 and no solid or secondary band, use the standard prepared scene, including two-sided material selection. Otherwise `Elevations::prepare` calls Vortex `first_person::appendBoundary` per compatible run on origin or binding changes. The unbounded side supplies no plane. Exterior edges copy the inside extent for physical surfaces. Exterior walking uses the default interval.
- `Preview3D::drawScene` supplies ordered material pairs, `RegionLayer::elevations` and `MaskedWallLayer::bands`. CPU workers and GPU SceneMaterials execute their respective `renderWithRegions` entry points. Vortex owns intersection, clipping, horizontal projection, lighting, depth testing and composition. The GPU attachment is borrowed by SDL until resize or reset. The SDL texture view is destroyed before its backing scene. Only validation clients download image data.
- `preview_navigation.cpp` uses Core vertical intersection and circle sliding. Editor policy supplies body, step and eye parameters. The preview locates each sprite base using the prepared region set and converts local Z to absolute Z before submitting instances, including flipped images. No gameplay policy crosses the engine boundary.

The ARCH-013/014 ownership self-review is **COMPLIANT** for this path. Public inputs flow from the independent editor through installed Core, CPU and optional GPU targets. The editor owns UI, authoring, history, file format, camera policy and presentation orchestration. The engine owns reusable geometry, execution, resources and worker coordination. Neither dependency direction nor the architectural contract changed. See [validation evidence](ve016-validation.md) for coverage and unresolved platform checks.

## Universal game levels

[VE-017](ve017.md) connects the external `LevelSource` registry to the existing automatic drawing. A provider owns all native parsing. Core validates snapshots and supplies the cell, planar and vertical queries. The editor converts coordinates once, maps source identities to editable objects and binds decoded images to the existing catalogs. Each host links one installed Vortex SDK. Provider descriptors declare external static archives and their ordered requirements. No game headers enter the editor.

`GameBrowser` works on a private source per request. Only the UI thread publishes a completed document. `WallEditor` updates ordered field overrides through the same command history as geometry. Dynamic links are rebuilt on network replacement. `Preview3D` reuses the standard worker and GPU paths, native view metadata and an immutable ray grid where available. Hardware tests check the effective backend on every frame.

[VE-017-FIX-001](grid.md) consumes the ARCH-022 grid and presentation metadata through the same coordinate mapping. The editor owns user preferences, picking, quantization, selection and the v9 metadata. Snap queries reuse Core segment contacts and projection. Committed group transforms pass through the existing planar subdivision and face checks. Selection and grid changes leave the network, scene revisions and source snapshot untouched. No new SDK or provider dependency is needed.

The ARCH-013/014 verdict for VE-017 is **COMPLIANT**. The host can load another binding through the same build option. World snapshots contain no authoring state. Neither the engine nor the bindings read editor files or drive the UI.

## Purpose

Vortex Editor is an independent, first-party application for editing existing Vortex-powered games and developing new games.

It consumes Vortex Engine through its public interfaces. It must not redefine engine responsibilities or impose editor-specific requirements on existing games.

## Architecture Authority

The authoritative architecture contract is:

https://github.com/xXNukem/Vortex-Engine/blob/main/docs/architecture-contract.md

This document is subordinate to VORTEX-ARCH-001 and does not authorize changes to Vortex Engine.

## Separation of Responsibilities

### Vortex Engine

Owns reusable rendering, geometry, audio, input, effects and other generic engine capabilities.

Its existing modules remain the authoritative implementation of these mechanisms.

### Vortex Editor

Owns visual editing workflows, selection, editing operations, undo/redo, workspace management and user interface.

It must not duplicate rendering or other engine implementations.

### Game-specific adapters

Interpret game-specific resources, entity definitions and data formats.

Original gameplay rules and proprietary formats must not become engine dependencies.

## Existing Engine Capabilities

| Component | Availability |
| --- | --- |
| Core geometry and graphics | Available |
| CPU raycasting and scene rendering | Available |
| Optional GPU rendering | Available |
| Sprite rendering and effects | Available |
| Audio mixing | Available |
| SDL3 input and presentation | Available |
| Generic authored Scene module | Planned |
| Generic Resources module | Planned |
| High-level Runtime module | Planned |
| First-party editing application | Vortex Editor consumes installed Vortex targets for its 3D preview. |

Planned engine modules are responsibilities defined by the architecture contract, not authorization to create new targets or APIs.

## GPU preview

The [optional build](../README.md#build-and-run) adds `Vortex::GPU`. Vortex's
`createPresenter` creates a single SDL GPU renderer and borrows its device
for the scene. The SDLRenderer3 ImGui backend continues to handle docking,
fonts and thumbnails. Switching to a second ImGui renderer would introduce
unnecessary swapchain and texture ownership changes.

Both backends share the prepared drawing, wall callback, masks, sprite bank,
view, material bindings and ordered region snapshot. Preview3D calls
`gpu::SceneMaterials::renderWithRegions` for bounded surfaces and
`renderSurfaces` for historical global planes. The latter can bind the same
image twice without a pixel swap. The catalog revision invalidates borrowed
image keys after replacement and undo. Motion reuses the atlas and topology.
See Vortex's GPU plane documentation for batch, precision and atlas limits.

After flushing pending SDL draws, the GPU path renders to the Vortex color
attachment and wraps it as an SDL texture using the GPU texture property.
It checks native identity before handing the texture to ImGui. Only the CPU
path runs RenderWorkers and uploads pixels. Neither path downloads frames
during playback. Drop the wrapper before resize, document retirement,
device reset or scene destruction. SDL releases device resources after use.
Scene objects are destroyed before the presenter, then the window.

The backend preference belongs to workspace.ini. Automatic and explicit GPU
both report failures and keep CPU preview available. Select GPU again to
retry a scene failure. A failed presenter requires a restart to retry device
creation. Idle previews draw on demand. FPS and milliseconds measure UI
frames including synchronization and presentation, not GPU duration.
PreviewGPU exercises real switching, target sampling, resizing, replacement
and undo. A missing device reports a CTest skip. Use matching sanitizer
builds of the installed engine and editor.

## CPU preview

CMake requests `find_package(Vortex CONFIG REQUIRED COMPONENTS CPU Core)`. The editor links `Vortex::CPU` and `Vortex::Core` directly. The existing ImGui backend owns SDL presentation. The CPU-only configuration requires no Vortex GPU, SDL input or full-frame presentation component.

- `src/walls.cpp` advances an in-memory revision for committed edits, undo, redo and document replacement. A separate reset revision identifies a new or opened level. Neither changes the file format.
- `src/preview.cpp` reads the current `LevelDocument` in ID order. Each segment supplies its endpoints and original 16-bit material to `vortex::prepareRaySurface` with a span of 1. The viewport reuses a `PreparedRayScene` until the origin, wall revision or mask classification changes. Textured walls use the camera-facing endpoint order from `PreparedRaySurface::facesCamera` to keep U increasing left to right. Rotation and resizing only require a new projection and frame.
- The editor chooses a 64-unit wall height, 32-unit eye height, 90-degree horizontal field of view, global floor and ceiling materials, and eight fallback colors indexed modulo eight for undefined IDs. `CameraPose` uses world X/Y and radians. `first_person::standardProjection` supplies both focal lengths. `View` borrows the scene and `SceneStyle` supplies the material callback. `Preview3D` creates one `first_person::RenderWorkers` with automatic thread selection on the first render and reuses it until shutdown. The UI thread serializes calls to `RenderWorkers::render`. Vortex distributes wall columns and plane rows across the pool and waits for completion before SDL upload. Background fill and wall coverage setup remain serial.
- The viewport owns the packed RGBA8888 pixel vector, `RenderBuffers` and streaming SDL texture. It multiplies the logical image area by ImGui's framebuffer scale, preserving aspect ratio up to 4096 pixels per axis and approximately four megapixels. Unchanged frames reuse the uploaded texture. ImGui draws it inside the docked panel. UI shutdown releases capture and destroys the texture before the SDL renderer.
- The editor routes relative motion through the existing SDL event pump only while the preview owns capture. Focus loss, hiding the panel, opening a dialog or leaving 3D releases it. Movement uses elapsed seconds capped at 100 ms per frame.

### Textured walls

The editor keeps sparse 16-bit material IDs in `LevelDocument`. Each definition refers to an immutable image shared with history. `src/materials.cpp` decodes PNG with libpng and BMP with SDL into row-major `vortex::Texture` RGB. Only the editor owns paths and original bytes. ImGui uses small SDL thumbnails cached per image and released on replacement, renderer reset or shutdown.

`Preview3D::update` borrows the frame’s material bindings through `SceneStyle::wallContext` during synchronous CPU rendering. The callback resolves `RayHit::type` and passes the existing texture through `first_person::WallCatalog::overrideTexture`. This avoids copying images into a second dense `TextureBank`. Vortex’s `WallCatalog::sample` validates the texture and selects the column from `segmentPosition` with span 1, including the last texel at the endpoint. The resulting `WallSample` borrows the texture. Vortex rasterizes rows using the full projected wall height, even for clipped walls. Missing images use the definition’s RGB fallback. Image changes invalidate the frame. A change between opaque and masked materials also invalidates the prepared wall lists. Collision segments remain independent of images.

VE-009 used the installed CPU/Core package from clean Vortex Engine revision `8b8819ebe8f6f6a6c968841fa98e9c39022c81e2` and its matching VORTEX-ARCH-001 contract. Self-review found the CPU material and thumbnail routes compliant with the ownership above. CTest’s `Materials` case samples asymmetric RGB pixels through the real renderer for both endpoint orders and three wall directions. It also checks replacement, undo, fallback and thumbnail lifetime. To verify manually, import two distinct images, change a selected wall in 3D, save and reopen the level in another folder with its textures. Remove one copy, reopen and check the fallback and replacement controls.

### Masked walls

VE-011A keeps the original PNG bytes and derives a byte mask at import or load. The binary alpha threshold of 128 applies to both the thumbnail and the wall sample. A fully covered texture stays on the opaque path. The editor prepares cutouts separately from the opaque `PreparedRayScene` and borrows them through `SceneStyle::maskedWalls`. The two lists share the same camera origin, endpoint convention and `WallCatalog` sampling. All authored segments remain in the collision list. No document migration is needed.

Vortex owns intersection ordering, vertical coverage and depth. In the shared floor/ceiling case, the editor calls `RenderWorkers::composeMaskedWalls` after the second plane draw and before sprites. Otherwise `RenderWorkers::render` handles the entire sequence. The UI thread keeps textures and masks immutable during each call. The `Materials` test compares color and depth against opaque and open views, including a sprite, a rear wall, a nearer control, both planes, resource replacement, history and reload.

### Global planes

VE-010 uses the same installed Vortex revision and architecture contract as VE-009. The editor supplies two optional catalog IDs, solid RGB colors and one world-space period. `SceneStyle::planeRepeat` applies to both planes. `RenderWorkers::render` fills the background from `floorColor` and `ceilingColor` before drawing walls. For each plane the editor sets that color from the selected material’s fallback or the surface’s own solid color. An empty `PlaneBank` slot leaves the background visible. With both slots empty the editor omits the bank.

`PlaneBank` owns its textures by value. On the UI thread, `FrameMaterials` temporarily swaps the decoded storage into the bank for the synchronous draw and restores it on scope exit. Wall callbacks resolve the same images from the bank during this interval. Concurrent wall callbacks only read the bindings and use a local `WallCatalog`. Only the UI thread swaps storage, outside the synchronized worker call. When both surfaces share one image, the first pass draws the floor. The editor transfers that same storage to the ceiling slot and calls `vortex::planes::render` with the original projection and `RenderBuffers::wallCoverage`. This ceiling-only pass remains sequential because the public standalone plane renderer accepts no worker pool. It avoids a second image allocation. Vortex owns row projection, occlusion, texture selection and world-space wrapping through its plane renderer and `plane_material` functions.

Self-review found these CPU paths compliant with VORTEX-ARCH-001. Plane edits advance the material revision without invalidating prepared walls or collision segments. The `Materials` test checks known texels, negative coordinates, shared storage, mixed solid and textured planes, image replacement, resizing and Inspector controls. The `Documents` test covers validation and protected writes. For a visual check, change Repeat from 64 to 32 inside a textured room, walk and turn, then save and reopen. Check both colors with a legacy level and test a missing image on a copy.

### Bounded planes

Legacy contour editing uses the VE-012C CPU APIs. `src/regions.cpp` uses `planes::RegionSet::replace` for the whole candidate set in ascending ID order. A successful replacement updates the index-to-ID mapping. A failure reports the engine's `RegionIssue` with stable IDs and one-based edge numbers. Committed geometry stays available for `locate` and drawing. The editor prepares it on document replacement and contour edits, including undo and redo. Camera, mode and material changes reuse that snapshot. See [authoring controls and restrictions](../README.md#drawing-regions).

In Regions mode, `Preview3D` supplies one `planes::RegionMaterials` pair per ID. An assigned image supplies a borrowed RGB texture. Missing images use the catalog fallback and unassigned surfaces use their solid RGB. `planes::RegionLayer` borrows the set and table for one synchronous `RenderWorkers::renderWithRegions` call. The UI thread keeps all inputs immutable. Shared images require no swaps or extra passes. Vortex projects and clips the surfaces, applies coverage and composes masked walls and sprites. The global path above remains separate.

The Regions and Materials tests cover editing, shared edges, exterior colors, texture sharing, depth through a grille and reload. For a visual check, connect two rooms with an open corridor, give each area a distinct floor and ceiling, place sprites behind a grille and compare both modes inside and outside after reopening. At 1280 × 720, a closed rectangle spanning X ±128 and Y ±96 with matching walls, camera at the origin facing +X and the default 90° field of view reproduces 18 background pixels along the wall/plane boundary on macOS arm64 with VE-012C. Projected centers can round just outside the contour. The editor preserves the original coordinates and engine ownership rules.

### Automatic geometry

The editor now needs a CPU/Core package with `buildPlanarSubdivision`,
`extractPlanarFaces`, `planarFaceParents` and `RegionSet::replaceFaces`.
Use a separate build directory and point `Vortex_DIR` at that installation's
`lib/cmake/Vortex`. Startup and File → New call `WallEditor::startAutomatic()`. The historical editor remains active only for v1–v5. No migration runs on open.

Version 6 stores `vertices` (ID and one double XY pair), `edges` (ID, canonical endpoint IDs and a nullable wall), `faces` (ID, anchor edge and origin vertex, floor and ceiling), and `next` (vertex, edge, wall, face and sprite). Positive decimal strings preserve 64-bit IDs. A zero next value means exhaustion. A wall stores its ID, original support ID, material number and active flag. The support may outlive its first piece. Catalogs, relative images, sprites, plane backgrounds and repeat use their previous encodings. Surface mode is implicitly bounded.

The reader rebuilds a temporary drawing through Core. Each input must correspond to one unique canonical atom. Anchors must point along outer uses with distinct bounded faces on their left. The reader checks full coverage, IDs, counters and references, prepares the regions and derives physical supports before replacing the workspace. Selection, camera, history, local indices and render caches stay transient.

Migration certifies historical contour rings against Core edge uses, then overlays walls through subdivision. `planarFaceParents` supplies finish inheritance. The first child keeps the source ID. A wall split keeps its initial ID on one fragment and shares its provenance across the others. Overlapping physical walls or uncertifiable matches stop conversion. [File controls](../README.md#vortex-editor-level-v7) describe the behavior change and copy policy.

```cpp
WallEditor editor;
editor.startAutomatic();
editor.create({0,0}, {256,0});
editor.create({256,0}, {256,192});
editor.create({256,192}, {0,192});
editor.create({0,192}, {0,0});
const RegionId room = editor.regionAt({64,96});
authoring::Issue issue;
const bool divided = editor.author(authoring::Add{{128,0},{128,192}}, &issue);
```

[Authoring](../src/authoring.h) assigns positive 64-bit IDs to vertices,
edges, optional wall bindings and face records. Only the vertex table owns
editable coordinates. Edges refer to their endpoints. Core supplies ordered
fragments, faces, holes, oriented sides and refinement relationships.
`Network` retains read-only incidence and prepared regions. Face records hold
an oriented anchor and two finishes. The region table and the material pairs
share ascending RegionId order. Selection uses a kind and a stable ID.
Exterior index zero is never published.

- `Add` accepts a material ID or an empty optional for a bare boundary.
  Existing identical coverage is reused. Conflicting coverage returns
  `Coincidence`. Explicit endpoint contacts use Core projection and a second
  subdivision against the projected vertices within one transaction.
- `Split` projects one cut. `OpenSpan` projects two cuts on one atomic edge
  and deactivates the middle wall. `SetWall` can open, restore or repaint an
  existing edge. Inactive bindings retain their ID and material. Only active
  edges block navigation, including masked walls.
- During subdivision the first piece in the old canonical direction keeps
  the edge and wall IDs. Straight contiguous pieces of the same original
  stroke and material share a derived ray surface. A bend, physical gap or
  material change breaks the span. Each resulting run maps the full image.
  Preserving arbitrary texture subranges would require additional engine support.
- Closing a loop creates a face with floor RGB (94,103,111) and ceiling RGB
  (62,77,95). On refinement the oriented anchor selects the continuing child.
  Other children inherit both finishes, including a new enclosed island.
  `Paint` edits only the chosen face. `Remove` deletes a geometric edge.
  The lower ID survives a merge. A `Merge` issue reports both IDs and the
  conflicting surfaces. Retry with explicit floor and ceiling donors.
  A face opened to the exterior is retired.
- `Move` changes the shared vertex once. Deformations match complete
  inherited outer cycles in either direction. A change that cannot establish
  a bijection this way returns `Ambiguous`. No area or centroid heuristic
  assigns finishes across a simultaneous split and merge.

Each successful gesture publishes one immutable candidate into the existing
128-entry history. IDs advance only on commit and remain reserved across undo.
Undo and redo reuse snapshots, including the original merge decisions.
Dirty compares authored values and face associations with the checkpoint.
The retained geometry is shared across paint and wall-state changes.
Camera, selection and navigation never rerun extraction. The existing regional
worker call consumes borrowed materials once per frame. Keep all edits on the
UI thread between synchronous draws.

For sanitizer checks, instrument the editor and the matching CPU library
consistently. Mixing a release library with instrumented libc++ vector operations
can produce a container annotation mismatch in `replaceFaces`.

### Visual sprites

VE-011 uses the same public CPU package and VORTEX-ARCH-001 contract as VE-010. The editor owns PNG import, binary alpha conversion, placement, selection and persistence. Vortex owns billboard projection, scaling, rasterization, masking and depth tests. Only walls participate in camera collisions.

`Preview3D` maps sprite resource IDs to slots in a persistent `vortex::sprites::Bank`. Each loaded slot holds a row-major RGB texture and a matching byte mask in `sprites::Image`. Index zero skips the pixel regardless of RGB. The anchor is at integer half-width and the bottom edge. Vortex reflects the anchor on flips, so the adapter raises the anchor Z by one visual height for Flip Y. Odd widths have half a source pixel of horizontal rounding.

Resource edits use `Bank::editImage` and layout changes invalidate `BankVersion`. Instance edits rebuild the lightweight `sprites::Instance` list without changing wall preparation or copying pixels. The UI thread keeps all inputs stable through the synchronous `RenderWorkers::render` call. One `first_person::SpriteLayer` in `SceneStyle::layers` shares depth across the instances.

When both planes borrow the same image, an empty layer requests Vortex's wall depth buffers. After the extra ceiling pass, the public `vortex::sprites::render` draws the instances with that depth and the same projection. This special sprite pass is serial because the standalone API has no worker argument. It prevents the second plane pass from painting over sprites.

The `Sprites` test checks known RGBA texels through both plane configurations, overlapping sprites, wall occlusion, resource replacement, history, file compatibility and map and Inspector interactions. To check visually, place two asymmetric signs in a textured room and a third behind a wall. Move and turn, change height and flips, then save and reopen the level with its textures.

### Preview navigation

`Preview3D` owns the shared `vortex::CameraPose`. The 2D canvas uses its existing screen/world transforms for placement and projects the marker from that pose. Only the drag anchor is held while aiming. Opening or creating a level resets camera framing. A new drawing follows the geometry bounds until the first nonempty preview, explicit placement or navigation.

`Preview3D::syncGeometry` rebuilds an ordered vector of `vortex::Segment` values when the committed wall revision changes. It borrows no pointers from the wall map. The editor supplies the horizontal displacement and `SlideSettings` with a default radius of 8, skin of 0.01 world units and up to six contacts. Vortex Core’s `slideCircle` handles initial overlap and uses `sweepCircleSegment` for sides and endpoints. Placement checks clearance with `closestSegmentPoint`. Exact centerline overlaps can block all movement. The editor warns and keeps the pose until the user moves or repositions it.

CTest's `Preview3D` case renders an empty level and a rectangular room through the installed CPU library. It checks wall colors in the CPU framebuffer and the SDL image, camera-relative preparation, editing, document replacement, resizing and resource cleanup. It also checks sliding, free movement, overlap, geometry changes, placement, cancellation and view switching.

## Integration Rules

1. Vortex Engine must never depend on Vortex Editor.
2. Existing public APIs and consumers must remain compatible.
3. No duplicate renderer or parallel engine implementation is permitted.
4. Existing games must not be forced to adopt the editor's project format.
5. The editor must support game-specific adapters without introducing game-specific logic into Vortex.
6. No universal ECS, physics system, scripting runtime, asset format or game loop may be imposed.
7. The [.velevel working format](../README.md#vortex-editor-level-v7) belongs to the editor. Game import and export contracts remain open.
8. Structural changes to Vortex require explicit owner approval under VORTEX-ARCH-001.

## First Development Milestone

Create an independent editing workflow capable of:

- Creating simple level geometry.
- Assigning wall, floor and ceiling materials.
- Positioning a player starting point.
- Saving and reopening editable data.
- Previewing the scene with Vortex Engine.

Use independent test content without proprietary game assets.

## Implementation Procedure

Before adding a capability:

1. Inspect the corresponding existing engine interfaces.
2. Identify the concrete missing functionality.
3. Determine whether the responsibility belongs to the editor or engine.
4. Avoid speculative modules and unnecessary abstractions.
5. Obtain explicit approval before structural engine changes.
6. Validate editor behavior and relevant existing consumers.

## Compatibility

Extremis RE, Wrath of Earth RE and other Vortex consumers retain their own gameplay, resource interpretation and application architecture.

Editor development must not require changes to their existing behavior.

## Open Design Questions

- Stable identity across independent reimports of a changed native level.
- Project-wide asset references across several authored levels.
- Optional simulation previews supplied by an external owner.

These decisions will be resolved incrementally from real implementation requirements.

## VE-018 moving geometry

The [door workflow](doors.md) uses the installed World mechanism, door
system and first-person moving surface contracts. Optional typed dynamics
retain native coordinates alongside the editable copy. Preview owns a
runtime per workspace, resolves door material and audio slots, supplies
camera and sprite cylinders and submits the overlay. Static geometry
revisions remain independent of playback. The GPU path continues to use
the configured Vortex presenter and existing scene materials. Audio uses
`Vortex::AudioSDL` with a lazily opened device, including CPU-only editor
builds. Install the engine with `VORTEX_ENABLE_SDL3=ON`.

The ARCH-013/014 and ARCH-022 ownership review is **COMPLIANT**.
The Core clock and analytic pose have no dependency on the editor,
file format or native game logic. The provider owns original resources,
trigger metadata and clock conversion. The editor owns handles, picking,
Inspector, undo, v10, cue choices and temporary preview access. Rebuild all
bindings with the same SDK fingerprint. A new game can supply the existing
typed record through its own binding.

## VE-019 shared authoring and sessions

[Controls, build and test workflow](ve019.md) covers the current 3D editor and Play split. Historical preview commands above describe the player. The perspective editor consumes Core spatial intersections and slab decomposition, CPU Frame and optional GPU Perspective. A directed surface tag resolves to the same editor ID on both backends. Static spans depend on XY topology. Image serials track the catalog. Moving quads represent door poses and billboards. Camera rotation repositions billboards from their immutable pivots. A cached camera and tint key avoids static redraws. Picking uses the prepared batches in host memory and skips holes in binary masks.

LevelSource::prepare is optional. Rebuild all bindings after the virtual interface change. The editor knows the source vocabulary and owns its document-to-trial comparison. Each provider owns native feasibility and slot translation. SDL starts the returned executable with a private directory. No converted game file, trial, player state or free camera is serialized into a level. The original fixed-view CPU and GPU scene paths continue to serve Vortex Preview.

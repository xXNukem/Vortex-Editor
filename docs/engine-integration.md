# Vortex Editor — Engine Integration

**Status:** CPU preview integrated

**Authority:** VORTEX-ARCH-001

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
| First-party editing application | Vortex Editor uses the installed CPU renderer for its 3D preview. |

Planned engine modules are responsibilities defined by the architecture contract, not authorization to create new targets or APIs.

## CPU preview

CMake requests `find_package(Vortex CONFIG REQUIRED COMPONENTS CPU Core)`. The editor links `Vortex::CPU` and `Vortex::Core` directly. The existing ImGui backend owns SDL presentation. Vortex GPU, SDL input and full-frame presentation components are unnecessary for this embedded image.

- `src/walls.cpp` advances an in-memory revision for committed edits, undo, redo and document replacement. A separate reset revision identifies a new or opened level. Neither changes the file format.
- `src/preview.cpp` reads the current `LevelDocument` in ID order. Each segment supplies its endpoints and original 16-bit material to `vortex::prepareRaySurface` with a span of 1. The viewport reuses a `PreparedRayScene` until the origin or document changes. Rotation and resizing only require a new projection and frame.
- The editor chooses a 64-unit wall height, 32-unit eye height, 90-degree horizontal field of view, uniform floor and ceiling, and eight temporary wall colors indexed modulo eight. `CameraPose` uses world X/Y and radians. `first_person::standardProjection` supplies both focal lengths. `View` borrows the scene and `SceneStyle` supplies the flat material callback. `first_person::render` performs all ray queries, projection, shading and rasterization.
- The viewport owns the packed RGBA8888 pixel vector, `RenderBuffers` and streaming SDL texture. It multiplies the logical image area by ImGui's framebuffer scale, preserving aspect ratio up to 4096 pixels per axis and approximately four megapixels. Unchanged frames reuse the uploaded texture. ImGui draws it inside the docked panel. UI shutdown releases capture and destroys the texture before the SDL renderer.
- The editor routes relative motion through the existing SDL event pump only while the preview owns capture. Focus loss, hiding the panel, opening a dialog or leaving 3D releases it. Movement uses elapsed seconds capped at 100 ms per frame.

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
7. The [.velevel working format](../README.md#vortex-editor-level-v1) belongs to the editor. Game import and export contracts remain open.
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

- Representation of persistent editable scenes.
- Relationship between authored geometry and prepared render scenes.
- Supporting grid-based and segment-based level layouts.
- Identity beyond individual walls and multi-level project serialization.
- Game-specific import and export capabilities.

These decisions will be resolved incrementally from real implementation requirements.

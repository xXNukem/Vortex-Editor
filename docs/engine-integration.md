# Vortex Editor — Engine Integration

**Status:** Initial integration specification  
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
| First-party editing application | Standalone workspace available in Vortex Editor. Engine preview is pending. |

Planned engine modules are responsibilities defined by the architecture contract, not authorization to create new targets or APIs.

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

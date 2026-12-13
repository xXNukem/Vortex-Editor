<div align="center">

<img src="https://raw.githubusercontent.com/xXNukem/Vortex-Engine/main/docs/images/vortex-engine-logo.png" alt="Vortex Editor" width="360">

# Vortex Editor

**Official editing and content creation tools for games powered by Vortex Engine.**

</div>

---

## Overview

Vortex Editor is a native toolset built to work alongside [Vortex Engine](https://github.com/xXNukem/Vortex-Engine).

Its purpose is twofold:

- **Edit and extend content for existing Vortex-based games**, including reconstructed classic FPS titles.
- **Create entirely new games and projects** using Vortex as the technological foundation.

Vortex Editor is not tied to a single game. It is intended to become the main authoring environment for the wider Vortex ecosystem, covering level design, resource organization, in-engine preview and, over time, broader game creation workflows.

## Goals

Vortex Editor is being designed to support:

- creation and editing of levels and playable spaces
- placement and editing of entities, objects and gameplay markers
- material and texture assignment
- project saving and loading
- real-time preview using Vortex Engine
- editing workflows for both existing games and brand-new projects
- future expansion toward full game-development tooling inside the Vortex ecosystem

## Relationship with Vortex Engine

Vortex Editor is a **separate repository and a separate application**.

It consumes Vortex Engine through its public interfaces, but Vortex Engine must remain independent from the editor itself. The editor builds on top of the engine; it does not become part of the engine.

This separation is important for the long-term Vortex ecosystem:

- **Vortex Engine** provides the core technology.
- **Vortex Editor** provides content creation and editing workflows.
- future Vortex tools, such as launchers or auxiliary utilities, can also evolve independently.

## Scope

The editor is intended to support two major use cases:

### 1. Editing existing Vortex-based games

Vortex Editor should allow developers to inspect, modify and expand projects built on Vortex, including classic FPS reconstructions and remasters.

This includes workflows such as:

- adjusting level layout
- moving objects and entities
- changing materials and visual composition
- testing the result directly through Vortex-powered preview

### 2. Creating new games

Vortex Editor should also make it possible to build completely new FPS projects on top of Vortex.

The long-term goal is for Vortex to become not just a reusable engine, but a full ecosystem where developers can create original games with dedicated first-party tools.

## Initial direction

The first milestone is focused on establishing the foundations for a minimal but real editing workflow:

1. define an editable scene/project model
2. create and modify basic level geometry
3. assign wall, floor and ceiling materials
4. place the player start position
5. save and reopen projects
6. preview and navigate the level using Vortex Engine

## Long-term vision

Vortex Editor is envisioned as a central part of the future Vortex ecosystem.

Over time, it may grow beyond basic level editing into a broader creation suite for first-person games, while still respecting the modular architecture and independence of Vortex Engine.

The aim is to provide a practical, native environment for both:

- preserving and extending classic-style games reconstructed with Vortex
- building new games from scratch with the same technology base

## Status

The desktop workspace runs independently of Vortex Engine. Viewport supports in-memory wall editing on a navigable 2D grid. Closing the editor discards the walls and edit history.

## Build and run

Use CMake 3.21+, a C++17 compiler, SDL3 with its CMake package and the pinned Dear ImGui docking submodule. On macOS with Homebrew SDL3, run these commands from the repository root.

```sh
git submodule update --init
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug -DCMAKE_PREFIX_PATH="$(brew --prefix sdl3)"
cmake --build build --parallel
ctest --test-dir build --output-on-failure
./build/VortexEditor
```

For Windows x64 with Visual Studio, initialize the same submodule and set `SDL3_DIR` to the directory containing the x64 SDL3 package configuration. Make the SDL3 DLL available on `PATH` for shared builds. From PowerShell, run

```powershell
cmake -S . -B build -A x64 -DSDL3_DIR="$env:SDL3_DIR"
cmake --build build --config Debug --parallel
ctest --test-dir build -C Debug --output-on-failure
.\build\Debug\VortexEditor.exe
```

## Workspace and display scaling

`src/main.cpp` owns the application lifetime and event loop. `src/ui.cpp` connects SDL3, SDL_Renderer and Dear ImGui. `src/appearance.cpp` defines the theme and scale. `src/workspace.cpp` owns the menus, panels, docking and settings.

Drag tabs to move or dock panels and drag dividers to resize them. **View** toggles panels. **View → Restore Default Layout** reopens all three panels with Resources on the left, Viewport in the center and Inspector on the right. It preserves the scale setting.

### 2D viewport

Scroll over the canvas to zoom around the pointer. Drag with the middle mouse button to pan. **Center** returns to the origin at the current zoom. The bottom bar shows world coordinates, the minor grid interval in world units and the camera zoom. Every fourth line is a major division.

`src/viewport.cpp` uses double precision with X increasing rightward and Y upward. At 100% camera zoom and 100% UI scale, one world unit spans one logical screen unit. The camera keeps its center and zoom through resizing, docking and UI scale changes. Camera state lasts for the session.

### Editing walls

| Control | Action |
| --- | --- |
| **Wall** (`W`) | Click the first endpoint, then click the second to commit. Each pair creates one independent wall. |
| **Select** (`V`) | Click a wall, drag its body to translate it or drag an endpoint to reshape it. Click empty space to clear the selection. |
| **Snap** (`G`) | Toggle grid snapping. Choose a world interval from 1 to 128 in powers of two. The default is 32. |
| **Escape** | Cancel the pending wall, drag or field edit. |
| **Delete** or **Backspace** | Delete the selected wall outside text fields. |
| **Edit → Undo / Redo** | Press Cmd+Z / Cmd+Shift+Z on macOS or Ctrl+Z / Ctrl+Shift+Z on Windows. |

Green marks the selection and blue shows a preview. Snap rounds pointer-created endpoints and endpoint moves in world coordinates. Moving a whole wall snaps the displacement to preserve its shape. Zoom changes the visual grid independently. Inspector accepts exact coordinates even with Snap enabled. Press Enter or leave a field to commit.

`src/walls.h` defines a wall with a stable session ID, two double-precision endpoints and a reserved 16-bit material ID (initially 0). The editor rejects coincident endpoints and non-finite lengths. It keeps up to 128 changes, counting each drag or field edit once. A new change clears redo. Geometry and history stay separate from camera and workspace preferences.

### Interface scale and settings

**View → UI Scale → Auto** is the default. Each frame, the editor divides SDL's window display scale by its pixel density to get the scale in window coordinates. Manual percentages (90–200%) multiply that value. On a scale change, the editor reapplies the base style and adjusts the embedded vector font. ImGui handles glyph density through its dynamic atlas. Mouse coordinates stay in window units and SDL_Renderer applies the framebuffer scale once.

ImGui saves docking, panel visibility and zoom automatically in `workspace.ini` under `SDL_GetPrefPath("Vortex", "Vortex Editor")`, including on normal shutdown. On first launch the editor can import a docked or repositioned prototype layout from `imgui.ini` in the working directory. It leaves the original file untouched. Three overlapping, undocked prototype panels receive the default layout.

### HiDPI validation

CTest uses a hidden SDL window to check scale changes, font density, mouse-to-framebuffer alignment, docking, settings reload and layout reset. The following hardware checks remain manual.

- On Retina, a conventional display and Windows x64 at 100%, 150% and 200%, check text sharpness and click targets near all four edges.
- Move the running window between displays with different scales. Change the OS scale, resize the window and check menu positioning, tab dragging and divider hit areas.
- Switch between manual zoom and Auto repeatedly. Confirm the original spacing returns. Restart with a custom layout and a hidden panel, then restore the default layout.

## License

Planned: MIT License.

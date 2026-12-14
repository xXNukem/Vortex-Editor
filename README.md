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

Edit walls on a 2D grid, preview them with Vortex Engine’s CPU renderer and save or reopen one Vortex Editor level at a time.

## Build and run

Use CMake 3.21+, a C++17 compiler, SDL 3.2+ with its CMake package, libpng 1.6+ with the simplified API and the pinned Dear ImGui docking submodule. CMake uses an installed nlohmann_json 3.12 package when available. Otherwise the first configure downloads version 3.12.0 and verifies its SHA-256 digest.

The editor requires an installed Vortex Engine package with CPU, Core and the public `vortex/render/first_person/walls/wall_catalog.h` header. The tested engine revision is `8b8819ebe8f6f6a6c968841fa98e9c39022c81e2` on `arch-020-closure`. The following commands assume a separate [Vortex Engine](https://github.com/xXNukem/Vortex-Engine) checkout at `../VortexEngine`. Adjust the source path to match your checkout. To reuse an installation, skip the engine build and set `Vortex_DIR` to the directory containing `VortexConfig.cmake`.

On macOS with Homebrew SDL3 and libpng (`brew install sdl3 libpng`), run these commands from the editor repository root.

```sh
git submodule update --init
cmake -S ../VortexEngine -B build/vortex-build -DCMAKE_BUILD_TYPE=Debug \
  -DBUILD_TESTING=OFF -DVORTEX_ENABLE_SDL3=OFF -DVORTEX_ENABLE_GPU=OFF \
  -DCMAKE_INSTALL_PREFIX="$PWD/build/vortex"
cmake --build build/vortex-build --parallel
cmake --install build/vortex-build
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug -DCMAKE_PREFIX_PATH="$PWD/build/vortex;$(brew --prefix sdl3)"
cmake --build build --parallel
ctest --test-dir build --output-on-failure
./build/VortexEditor
```

For Windows x64 with Visual Studio, supply x64 libpng and zlib through your CMake toolchain or prefix, initialize the same submodule and set `SDL3_DIR` to the directory containing the x64 SDL3 package configuration. Make the SDL3 DLL available on `PATH` for shared builds. From PowerShell, run

```powershell
cmake -S ../VortexEngine -B build/vortex-build -A x64 -DBUILD_TESTING=OFF -DVORTEX_ENABLE_SDL3=OFF -DVORTEX_ENABLE_GPU=OFF
cmake --build build/vortex-build --config Debug --parallel
cmake --install build/vortex-build --config Debug --prefix "$PWD/build/vortex"
cmake -S . -B build -A x64 -DSDL3_DIR="$env:SDL3_DIR" -DCMAKE_PREFIX_PATH="$PWD/build/vortex"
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

`src/walls.h` defines a wall with a stable 64-bit ID, two double-precision endpoints and a 16-bit material ID (initially 0). Edit the material number in Inspector. The editor rejects coincident endpoints and non-finite lengths. It keeps up to 128 changes, counting each drag or field edit once. A new change clears redo. Geometry and history stay separate from camera and workspace preferences.

### Wall materials

1. Choose **Resources → Import Texture** and pick a PNG or BMP. Each import creates one material named after the file and highlights it in green. Its new positive ID skips existing definitions and numbers already assigned to walls.
2. Select a wall in 2D. In **Inspector**, choose a thumbnail below **Material ID** or enter a number directly. In 3D you can change the selected wall’s material and see the result as soon as the edit commits.
3. Click a Resources row to choose the active material for **Replace Image**. Replacement keeps its ID and updates every wall, floor and ceiling using it. Selecting a row alone leaves the walls unchanged. Import, replacement and assignment share the wall undo history.

PNG uses libpng and composites transparency over black. SDL loads uncompressed 24/32-bit Windows BMP files with a 40-byte DIB header. Walls are opaque. Each image may use up to 16 MiB on disk, 4096 pixels per side and 4,194,304 pixels total. A level holds up to 512 definitions and 128 MiB of source bytes plus decoded RGB combined. The undo list also has a 128 MiB image budget, so large imports may shorten it.

The preview fits the full image once across a wall and once from ceiling to floor. Drawing the endpoints in reverse or viewing the other side keeps the image readable from left to right. The image stretches when its aspect ratio differs from wall length divided by 64. Use a 2:1 image for a 128-unit wall to preserve proportions.

### Floor and ceiling

In **Inspector**, open **Level surfaces** below the selected wall or clear the wall selection to show the controls directly. Choose a material by thumbnail for **Floor** and **Ceiling**. Both use the Resources catalog. Select **Solid** to edit the surface’s RGB channels instead. A material with an unavailable image displays its own fallback color and retains its ID for repair.

**Repeat** sets one positive, finite period in world units for both surfaces. The default is 64. Each image fills a square tile aligned with the world X and Y axes, so a period of 32 fits twice as many tiles along each axis. The grid stays anchored as the camera moves. Camera zoom, UI scale and framebuffer size do not set the tile size.

Press Enter or leave a numeric field to apply one edit. **Reset surfaces** restores both solid colors and the default period in one step. All changes use the same Undo/Redo history as walls. These settings apply to the entire level.

### 3D preview

Choose **3D** in the Viewport toolbar. Click inside the image to capture the mouse. Move with **W/S**, strafe with **A/D**, and move the mouse horizontally to turn. Press **Escape** to release the pointer before using other controls. **Reset Camera** returns to the level bounds. **2D** restores the editing canvas with its previous zoom and center.

The initial view looks diagonally from the bounds midpoint. For a single wall, it faces the midpoint from one side. This framing works for rectangular rooms but does not detect enclosed space. Endpoint coordinates are read-only in 3D. Undo and redo remain available.

**Collision** starts enabled. The camera slides along walls and stops at corners. Use **R** to set the radius to 4, 8 (default), 12 or 16 world units. Clear **Collision** to pass through walls. If an edit or a larger radius puts the camera inside a wall’s clearance, move away from the contact. If the center lies exactly on a wall, reposition in 2D or temporarily disable collision.

### Positioning the preview camera

The blue marker on the 2D map shows the shared 3D position, facing direction and horizontal field of view. Select **Camera** (`C`) and click to move the camera without changing its angle. Drag from a new position to aim, or drag from the center of the existing marker to turn in place. The pending direction appears in amber. Release to confirm or press **Escape** before releasing to cancel. A red marker indicates insufficient clearance. With collision enabled, an invalid placement leaves the previous pose intact.

Placement uses the exact map position, independent of wall snapping. **Select** (`V`) and **Wall** (`W`) resume geometry editing. Switching views preserves the preview camera. **Center** only affects the 2D map. Camera movement and collision settings stay out of undo history and `.velevel` files.

To validate the preview, draw four walls around a rectangle, assign a different material number to one side and switch to 3D. Walk diagonally into a wall and then a corner. Disable collision, cross a wall and check the marker in 2D. Drag to place the camera back inside, switch to 3D and verify the direction. Release the pointer, resize and redock the panel, then return to 2D. Move a wall, revisit 3D and compare undo and redo. Save, reopen and check the same geometry. Check focus loss and Escape on each target platform. See [CPU preview integration](docs/engine-integration.md#cpu-preview) for the rendering path and limits.

### Level documents

| File menu | macOS / Windows | Behavior |
| --- | --- | --- |
| New | Cmd+N / Ctrl+N | Start with an empty, untitled level. |
| Open | Cmd+O / Ctrl+O | Choose and validate a level before replacing the current one. |
| Save | Cmd+S / Ctrl+S | Write to the active path or ask for one on first save. |
| Save As | Cmd+Shift+S / Ctrl+Shift+S | Save a copy and use its path for subsequent saves. |

The window title shows the file name and an asterisk when committed walls, materials or level surfaces differ from the last save or load. Undo, redo and manual edits can return the level to its saved state. Saving preserves selection, history and camera. New and successful Open clear the selection, unfinished operations and history.

Before New, Open, Exit or a window close, **Save** writes pending changes before continuing, **Don't Save** continues without writing, and **Cancel** stays in the editor. Cancelling a file dialog or failing to save stops the pending action. If Open fails, the current level remains available even after **Don't Save**. The editor displays errors in a modal dialog.

#### Vortex Editor Level v3

`.velevel` is an editor-only UTF-8 JSON working format. It imposes no file requirements on Vortex Engine or games. Opening a v1 file preserves all wall data and starts with an empty catalog. Version 2 also preserves the material catalog and relative image references. Both older versions start with solid floor and ceiling colors and a 64-unit period. Only explicit saves write v3. This example shares a material between a wall and the floor.

```json
{
  "format": "Vortex Editor Level",
  "version": 3,
  "planes": {
    "floor": {"material": 7, "color": [69, 74, 79]},
    "ceiling": {"material": null, "color": [41, 52, 69]},
    "repeat": 64.0
  },
  "materials": [
    {"id": 7, "name": "Brick", "texture": "textures/0123456789abcdef0123456789abcdef.png", "fallback": [192, 202, 177]}
  ],
  "walls": [
    {"id": "9007199254740993", "a": [-32.25, 0], "b": [64, 128], "material": 7}
  ]
}
```

`walls` may be empty. Each ID is a unique positive unsigned 64-bit integer encoded as a decimal string without leading zeros to preserve every bit. Endpoints are world-space [x, y] pairs written with round-trip double precision. Their distance must be finite and positive. Material IDs are integers from 0 to 65535. Undefined wall material numbers keep the previous eight-color palette. All versions reject malformed JSON, missing, duplicate or extra fields and invalid walls. Unsupported versions are rejected. Lengths, camera, workspace settings and undo history stay outside the file.

Versions 2 and 3 require a `materials` array, which may be empty. Each definition has a unique 16-bit ID, a nonempty UTF-8 name up to 255 bytes, three integer fallback channels (0–255) and a relative image path. Paths use `textures/`, 32 lowercase hexadecimal digits and `.png` or `.bmp`. Invalid definitions and paths fail the load. Missing or unreadable images keep their references and use their fallback colors. Select the affected entry in Resources and use **Replace Image** to repair it.

Version 3 requires `planes` with `floor`, `ceiling` and a shared finite `repeat` greater than zero. Each surface stores a solid `color` as three integers from 0 to 255 and a `material` set to an existing catalog ID or `null` for solid color. ID 0 is distinct from `null`. The solid color is retained while a material is assigned. The example uses the default solid colors.

**Move the level and its sibling `textures/` folder together.** Import retains the original bytes in memory. Save and Save As copy available images before publishing the level. Existing files must match exactly. A conflicting file stops the save. Replacements use fresh names, so older levels and the source images remain intact. Failed saves attempt to remove only newly created files. Old images can remain in the folder because other levels may still reference them.

`src/document.cpp` validates the complete level in memory. Saving writes and closes an exclusive temporary file in the destination directory before requesting replacement by rename. The editor never deletes the original as a fallback. Replacement depends on the filesystem. There is no power-loss guarantee, autosave or crash recovery. `src/document_ui.cpp` handles asynchronous SDL file dialogs and processes results on the UI thread, including file I/O.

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

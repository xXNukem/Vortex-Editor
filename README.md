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

Draw walls to generate bounded floors and ceilings, place sprites on a 2D grid, preview them with Vortex Engine on CPU or GPU and save or reopen one Vortex Editor level at a time.


## Local editor and engine pairing

The ARCH-022 base in `VORTEX_ENGINE_REVISION` is
`3e512f07c01917f2023535d9642df40495f5dc68`.
The VE-017 through VE-019 extensions require the matching local provider and rendering APIs. The tested SDK source manifest SHA-256 is
`33833d7854823a8ba45a9a171e62db97066b39acc4318accf5ee1bb1d18a0885`.
The definitive Git revision is pending. Rebuild and install the matching sources before configuring the editor.

See the [authoring guide](docs/authoring.md) for navigation, vertex editing, room finishes, heights, v7 and manual checks. Open the [Vertical Showcase](examples/VE-016/README.md) to walk the stairs and explore the two rooms. [Validation notes](docs/ve016-validation.md) record the local measurements and platform coverage.

## 3D authoring and Play

Use **2D** and **3D** to edit the same document. Drag floors, ceilings, walls, vertices or objects, apply finishes and build stair flights. **Play** creates a temporary player. The arrow chooses Vortex Preview or a compatible native runtime supplied by the source. See [controls, session boundaries and tests](docs/ve019.md) and [Authoring Showcase](examples/VE-019/AuthoringShowcase.velevel).

## Doors

In an automatic level choose **Door** (D) and click two endpoints, or right-click
a wall and choose **Convert to Door**. Select the frame to edit the door or
play it in 2D and 3D. In captured Vortex Preview use **E** near a door. Try the
[Door Showcase](examples/VE-018/README.md) and see [controls, timing, audio and v10](docs/doors.md).

## Open a game level

Build with the [external provider bindings](docs/ve017.md#build-with-providers). Open **File → Open Game Level**, choose a provider, locate its original media and select a level. The plan opens in 2D with editable geometry and resources. Use **View → Fit Level**, **View → Map layers** and **3D** to inspect it. Save a separate document (v10 with typed doors, otherwise v8 or v9 with [custom grid settings](docs/grid.md)) and keep its sibling `textures/` directory with it. These copies also work in builds without the providers. See [VE-017](docs/ve017.md) for the import mapping, limits and regression commands.

## Build and run

Use CMake 3.21+, a C++17 compiler, SDL 3.2+ with its CMake package, libpng 1.6+ with the simplified API and the pinned Dear ImGui docking submodule. CMake uses an installed nlohmann_json 3.12 package when available. Otherwise the first configure downloads version 3.12.0 and verifies its SHA-256 digest.

The editor requires an installed Vortex Engine package with CPU, Core, Audio, AudioSDL, the VE-019 perspective and trial APIs, the VE-018 door API, the VE-012D.2C planar and regional APIs (`extractPlanarFaces`, `planes::RegionSet::replaceFaces` and `RenderWorkers::renderWithRegions`) and the VE-011A masked wall API (`first_person::MaskedWallLayer` and `RenderWorkers::composeMaskedWalls`). Reinstall the updated engine and rebuild consumers together with the new `RegionLayer::elevations`, `MaskedWallLayer::bands` and `VerticalRange` APIs. CPU is the default build option. The [GPU preview](docs/engine-integration.md#gpu-preview) also requires SDL 3.4+ and a Vortex package with regional GPU support. The following commands assume a separate [Vortex Engine](https://github.com/xXNukem/Vortex-Engine) checkout at `../VortexEngine`. Adjust the source path to match your checkout. To reuse an installation, skip the engine build and set `Vortex_DIR` to the directory containing `VortexConfig.cmake`.

For a GPU build on macOS, run these commands from the editor repository root.

```sh
cmake -S ../VortexEngine -B build/sdk-gpu -DCMAKE_BUILD_TYPE=Release \
  -DBUILD_TESTING=OFF -DVORTEX_ENABLE_SDL3=ON -DVORTEX_ENABLE_GPU=ON
cmake --build build/sdk-gpu --parallel
cmake --install build/sdk-gpu --prefix "$PWD/build/gpu-package"
cmake -S . -B build/gpu -DCMAKE_BUILD_TYPE=Release -DVORTEX_EDITOR_GPU=ON \
  -DVORTEX_EDITOR_EXPECT_FINGERPRINT=33833d7854823a8ba45a9a171e62db97066b39acc4318accf5ee1bb1d18a0885 \
  -DVortex_DIR="$PWD/build/gpu-package/lib/cmake/Vortex"
cmake --build build/gpu --parallel
ctest --test-dir build/gpu --output-on-failure
./build/gpu/VortexEditor
```

Use **View → Rendering Backend** to choose Automatic, CPU or GPU without restarting.
Automatic prefers GPU. The menu shows the selected option, device and any error.
The viewport shows the effective backend, render size and UI frame statistics.
The workspace remembers the choice across sessions. Levels remain portable.

To build the CPU engine too on macOS with Homebrew SDL3 and libpng (`brew install sdl3 libpng`), run these commands from the editor repository root.

```sh
git submodule update --init
cmake -S ../VortexEngine -B build/vortex-build -DCMAKE_BUILD_TYPE=Debug \
  -DBUILD_TESTING=OFF -DVORTEX_ENABLE_SDL3=ON -DVORTEX_ENABLE_GPU=OFF \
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
cmake -S ../VortexEngine -B build/vortex-build -A x64 -DBUILD_TESTING=OFF -DVORTEX_ENABLE_SDL3=ON -DVORTEX_ENABLE_GPU=OFF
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

Choose **View → Navigation**. Trackpad scroll pans in two axes. Pinch zooms at the cursor when SDL reports the gesture. A mouse wheel zooms vertically and pans horizontally with tilt or Shift. Cmd/Ctrl + wheel zooms in either profile. Pan with middle drag or Space + left drag. **Center** returns to the grid origin at the current zoom. The bottom bar shows world coordinates, visible X/Y spacing, snap mode, precision and zoom.

Choose **View → Grid Settings** to edit the cell size, origin, subdivisions, major lines, axes, palette and snapping. The toolbar has separate cell and precision menus. Automatic uses provider coordinates and estimates a lattice for maps without cells. Imported geometry moves by relative increments by default. See [Adaptive grid and precision editing](docs/grid.md) for user presets, exact entry, group moves and v9.

`src/viewport.cpp` uses double precision with X increasing rightward and Y upward. At 100% camera zoom and 100% UI scale, one world unit spans one logical screen unit. The camera keeps its center and zoom through resizing, docking and UI scale changes. Camera state lasts for the session.

### Editing walls

| Control | Action |
| --- | --- |
| **Wall** (`W`) | Click the first endpoint, then click the second to commit. Each pair is one edit. Crossings and junctions split the affected edges. |
| **Region** (`R`) | Draw connected open boundaries. Click the first vertex to close a loop, or press Enter to finish a chain. |
| **Select** (`V`) | Click a wall or face, or drag a shared vertex. Shift targets faces. Alt targets edges. Click empty space to deselect. |
| **Snap** (`G`) | Toggle all snapping. Hold X to suspend it. New drawings start at 32 world units with factory settings. |
| **Escape** | Cancel the pending wall, drag or field edit. |
| **Delete** or **Backspace** | Join a compatible vertex, remove a physical panel or sprite, or remove the selected geometric boundary. Legacy regions can also be deleted. |
| **Edit → Undo / Redo** | Press Cmd+Z / Cmd+Shift+Z on macOS or Ctrl+Z / Ctrl+Shift+Z on Windows. |

Gold highlights the hover target. Green marks the selection and blue shows a preview. A diamond marks the effective point. In automatic drawings use Cmd/Ctrl-click to group vertices, edges and objects. Drag any member to move the group. Escape cancels the gesture. Zoom hides crowded subdivisions and keeps the chosen snap interval. Inspector accepts exact coordinates with Enter.

Automatic edges link two shared vertices. A physical wall has its own 64-bit ID and takes the active material or palette ID 0. Edit the material number in Inspector. The editor rejects coincident endpoints and non-finite lengths. It keeps up to 128 changes, counting each drag or field edit once. A new change clears redo. Geometry and history stay separate from camera and workspace preferences.

### Wall materials

1. Choose **Resources → Import Texture** and pick a PNG or BMP. Each import creates one material named after the file and highlights it in green. Its new positive ID skips existing definitions and numbers already assigned to walls.
2. Select a wall in 2D. In **Inspector**, choose a thumbnail or enter a number directly. In 3D you can change the selected wall’s material and see the result as soon as the edit commits.
3. Click a Resources row to choose the active material for **Replace Image**. Replacement keeps its ID and updates every wall, floor and ceiling using it. Selecting a row alone leaves the walls unchanged. Import, replacement and assignment share the wall undo history.

Import and assign a PNG as usual to make a grille or fence. Wall textures and thumbnails use a binary mask. Alpha 0–127 reveals the scene behind the wall, including sprites. Alpha 128–255 keeps the original RGB, including opaque black. The entire segment still blocks movement. Floor and ceiling textures retain their original libpng composite over black. SDL loads uncompressed 24/32-bit Windows BMP files with a 40-byte DIB header as opaque RGB.

Each image may use up to 16 MiB on disk, 4096 pixels per side and 4,194,304 pixels total. A level holds up to 512 materials and 512 sprite resources. Together they may use 128 MiB for source bytes, decoded RGB and binary masks. Fractional-alpha surface images also retain the separate RGB used by planes. The undo list also has a 128 MiB image budget, so large imports may shorten it.

The preview fits the full image once across a wall and once from ceiling to floor. Drawing the endpoints in reverse or viewing the other side keeps the image readable from left to right. The image stretches when its aspect ratio differs from wall length divided by its visible height. A 128 by 64 wall fits a 2:1 image.

### Floor and ceiling

With **Select**, click inside the desired face and use **Inspector**. Choose a material by thumbnail for **Floor** and **Ceiling**. Both use the Resources catalog. Select **Solid** to edit the surface’s RGB channels instead. A material with an unavailable image displays its own fallback color and retains its ID for repair.

**Repeat** sets one positive, finite period in world units for both surfaces. The default is 64. Each image fills a square tile aligned with the world X and Y axes, so a period of 32 fits twice as many tiles along each axis. The grid stays anchored as the camera moves. Camera zoom, UI scale and framebuffer size do not set the tile size.

Press Enter or leave a numeric field to apply one edit. **Reset surfaces** restores both solid colors and the default period in one step. All changes use the same Undo/Redo history as walls. Find the common period and exterior colors in **Level surfaces**.

### Automatic floors and ceilings

Use **Region** to draw a walkable inset. Enclosed faces inherit finishes and heights. Shift-click a face to set **Floor Height**, **Ceiling Height**, **Solid**, **Walls**, lower and upper walls and horizontal materials in Inspector. A shared physical wall can have a separate finish toward each room. Select the wall for left and right controls or Alt-select an open step for per-edge overrides. Double-click to insert vertices or use **Insert Vertex** from the right-click menu. See [authoring](docs/authoring.md) for collision, snap, merge and history behavior.

New starts with **Wall** active. Close a loop with two clicks per wall. Switch to **3D** to see its floor and ceiling. A complete divider creates two faces. A short partition stays a wall. A closed loop inside a room has its own finishes. Blue outlines show bounded faces and green highlights all boundaries of the selected face, including holes. The exterior has background colors only. Collision affects movement.

- Select a vertex to edit X/Y or inspect incident edges. Moving it updates all attached geometry in one step. Ambiguous changes are rejected.
- Select a wall and choose **Open middle third** for a passage, or **Split at midpoint** for finer control. **Make opening** keeps the dashed boundary and both faces. **Restore wall** brings back collision and the previous finish.
- **Remove boundary** deletes the edge itself. A merge with different finishes asks for a floor and a ceiling. Cancel keeps both faces. Opening a loop to the exterior by removing an edge retires its face.
- Try [Passage](examples/VE-012D.2EF/Passage.velevel) with the adjacent textures directory. Place the camera with **C** near (-188, -16) and drag right before entering 3D.

### Drawing historical regions

These controls apply to historical levels only.

**Inspector → Global / Regions** controls the whole level. Choose **Global** only for infinite planes. Versions 1–4 open in Global and v5 keeps the saved mode. **Regions** draws only the surfaces inside your contours. The global solid colors become the lower and upper backgrounds, even if the global planes have assigned materials. Both modes keep all assignments and the shared repeat period. With no regions, the bounded view shows only backgrounds, walls and sprites. Drawing walls alone does not define the floor or ceiling. Turning off Collision only changes camera movement. Switching modes is undoable. Drawing and deleting contours leave the mode unchanged.

1. Choose **Region** (`R`) in 2D. Click successive corners with Snap on or off. Click the first point or press **Enter** to close. **Backspace** removes the last draft point and **Escape** cancels. A rejected contour stays editable in red. Only a successful close creates a region and returns to Select.
2. With **Select** (`V`), click inside a region. Drag inside to move it, or drag a square vertex handle. Walls and sprites have priority. Hold **Shift** to target regions alone. A shared boundary belongs to the lowest region ID. **Delete** removes the selection.
3. In Inspector, edit X/Y in 2D. **Split** inserts a midpoint after that vertex, updating both owners of a shared edge in one edit. **Remove** deletes one vertex if the resulting set is valid. Invalid edits leave the saved geometry and undo history intact.
4. Choose **Floor** and **Ceiling** materials or solid colors on the selected region. Switch to **3D** to inspect changes. **Level surfaces** controls the common period and background colors.

Draw one simple convex or concave contour per region, in either direction. Regions can touch at vertices or share whole edges. Subdivide both sides at every junction. Holes, crossings, overlaps, nested contours, partial edges and unpaired T junctions are rejected. Contours never add or move walls and never block the camera.

### Sprites

1. Choose **Resources → Import Sprite** and select a PNG. The highlighted sprite row is the active resource. **Replace PNG** changes the image for all its instances and preserves their IDs.
2. In 2D, choose **Sprite** (`S`). The marker follows the cursor with the current Snap interval. Click once per instance. **Escape** or **Select** (`V`) ends placement.
3. Click or drag a marker with **Select**. A wall endpoint takes priority, followed by the nearest sprite center and then a wall body. For overlapping markers, expand **Instances** under the active resource to select a specific ID. **Delete** or **Backspace** removes the selection in 2D.
4. In **Inspector**, choose the resource and edit X, Y, Z, Height, Flip X or Flip Y. Press Enter or leave a numeric field to apply it. Z is the bottom edge in world units above the floor, initially 0. Height defaults to 32. The 2D marker stays a fixed UI size. In 3D, sprites face the camera and keep the PNG aspect ratio. They have no collision or game behavior.

The sprite importer keeps straight RGB and converts alpha 0–127 to transparent and 128–255 to opaque. Opaque black stays visible. Thumbnails use the same binary mask. Each drag, property edit, import or replacement participates in the existing undo history.

### 3D and playback

Choose **3D** to select and edit surfaces. Drag the right button to look around. The camera can fly past walls and doors. Use **Play** to test movement with collisions. In Vortex Preview, click inside the image to capture the mouse. Move with **W/S**, strafe with **A/D** and turn with the mouse. Press **Escape** to release the pointer. **Stop** returns to the previous view.

**View → 3D Navigation** adjusts eye offset, body height and maximum step. The launch menu also offers collision, speed and radius. The blue 2D marker sets a temporary test pose. Select **Camera** (`C`) and click or drag to aim. For imported levels the authored start entity is the default. The 3D camera, test pose and player occupy separate state. Neither camera navigation nor playing creates document history. See [VE-019](docs/ve019.md) for all operations and restrictions.

### Level documents

| File menu | macOS / Windows | Behavior |
| --- | --- | --- |
| New | Cmd+N / Ctrl+N | Start with an empty, untitled level. |
| Open | Cmd+O / Ctrl+O | Choose and validate a level before replacing the current one. |
| Save | Cmd+S / Ctrl+S | Write to the active path or ask for one on first save. |
| Save As | Cmd+Shift+S / Ctrl+Shift+S | Save a copy and use its path for subsequent saves. |

The window title shows the file name and an asterisk when committed walls, materials, level surfaces, regions, sprite resources or instances differ from the last save or load. Undo, redo and manual edits can return the level to its saved state. Saving preserves selection, history and camera. New and successful Open clear the selection, unfinished operations and history.

Before New, Open, Exit or a window close, **Save** writes pending changes before continuing, **Don't Save** continues without writing, and **Cancel** stays in the editor. Cancelling a file dialog or failing to save stops the pending action. If Open fails, the current level remains available even after **Don't Save**. The editor displays errors in a modal dialog.

#### Vortex Editor Level v7

Documents with doors or a typed game door snapshot use [v10](docs/doors.md#document-v10). Other documents with custom grid metadata use [v9](docs/grid.md#file-format). Ordinary automatic documents save as [v7](docs/authoring.md#level-v7). Opening v6 preserves the level with 0–64 ranges and the original finish on both sides. Keep the adjacent `textures` directory with the file. See the [reconstruction contract](docs/engine-integration.md#automatic-geometry) for IDs, anchors and validation.

Opening v1–v5 keeps the legacy tools and surfaces. Save retains the original format when it can represent every edit. Newer historical features require confirmation to write v5. **File → Migrate to automatic copy** previews the counts and creates a new file with v7 geometry at an unused path. Cancel leaves the original session intact. Migration makes every closed face finite. Explicit contours, including inactive ones, supply finishes first. Remaining faces use global finishes in Global mode or the regional defaults. Resolve overlapping physical walls before converting. The copy requires a destination supporting hard links for exclusive publication.

#### Vortex Editor Level v5

`.velevel` is an editor-only UTF-8 JSON working format. It imposes no file requirements on Vortex Engine or games. Opening a v1 file preserves all wall data and starts with an empty catalog. Version 2 also preserves the material catalog and relative image references. Both older versions start with solid floor and ceiling colors and a 64-unit period. Version 3 preserves the global surfaces. Versions 1–3 open with no sprites. Versions 1–4 open in Global mode with no regions. Only explicit saves write v5. This example shares a material between a wall and the floor.

```json
{
  "format": "Vortex Editor Level",
  "version": 5,
  "surfaceMode": "regions",
  "regions": [
    {
      "id": "1",
      "contour": [[-64, -64], [64, -64], [64, 128], [-64, 128]],
      "floor": {"material": 7, "color": [94, 103, 111]},
      "ceiling": {"material": null, "color": [62, 77, 95]}
    }
  ],
  "planes": {
    "floor": {"material": 7, "color": [69, 74, 79]},
    "ceiling": {"material": null, "color": [41, 52, 69]},
    "repeat": 64.0
  },
  "materials": [
    {"id": 7, "name": "Brick", "texture": "textures/0123456789abcdef0123456789abcdef.png", "fallback": [192, 202, 177]}
  ],
  "spriteResources": [
    {"id": 1, "name": "Sign", "texture": "textures/abcdef0123456789abcdef0123456789.png"}
  ],
  "sprites": [
    {"id": "1", "resource": 1, "x": -16, "y": 32, "z": 0, "height": 32, "flipX": false, "flipY": false}
  ],
  "walls": [
    {"id": "9007199254740993", "a": [-32.25, 0], "b": [64, 128], "material": 7}
  ]
}
```

`walls` may be empty. Each ID is a unique positive unsigned 64-bit integer encoded as a decimal string without leading zeros to preserve every bit. Endpoints are world-space [x, y] pairs written with round-trip double precision. Their distance must be finite and positive. Material IDs are integers from 0 to 65535. Undefined wall material numbers keep the previous eight-color palette. All versions reject malformed JSON, missing, duplicate or extra fields and invalid walls. Unsupported versions are rejected. Lengths, camera, workspace settings and undo history stay outside the file.

Versions 2–5 require a `materials` array, which may be empty. Each definition has a unique 16-bit ID, a nonempty UTF-8 name up to 255 bytes, three integer fallback channels (0–255) and a relative image path. Paths use `textures/`, 32 lowercase hexadecimal digits and `.png` or `.bmp`. Invalid definitions and paths fail the load. Missing or unreadable images keep their references and use their fallback colors. Select the affected entry in Resources and use **Replace Image** to repair it.

Versions 3–5 require `planes` with `floor`, `ceiling` and a shared finite `repeat` greater than zero. Each surface stores a solid `color` as three integers from 0 to 255 and a `material` set to an existing catalog ID or `null` for solid color. ID 0 is distinct from `null`. The solid color is retained while a material is assigned. The example uses the default solid colors.

Versions 4–5 require `spriteResources` and `sprites` arrays, both allowed to be empty. Sprite resource IDs are unique integers from 1 to 65535, independent of material IDs. Names follow the material rules and references must use the relative PNG path pattern. Each instance has its own unique positive 64-bit decimal string ID, independent of wall IDs, and must reference a defined sprite resource. Coordinates and height are finite doubles, height must be positive, the top must be finite and both flips must be booleans. A missing or unreadable PNG leaves the resource and instances editable. Resources marks it missing, the map draws a cross and the preview skips it until repaired with **Replace PNG**.

Version 5 requires `surfaceMode` (`"global"` or `"regions"`) and a `regions` array, possibly empty. Each region has a unique positive 64-bit decimal string ID, a `contour` of ordered double-precision XY pairs with implicit closure and two surfaces using the same schema as global planes. The editor validates all references and submits the complete set to Vortex in ascending ID order, even in Global mode. Only authoring data is serialized.

**Move the level and its sibling `textures/` folder together.** Import retains the original bytes in memory. Save and Save As copy available images before publishing the level. Existing files must match exactly. A conflicting file stops the save. Replacements use fresh names, so older levels and the source images remain intact. Failed saves attempt to remove only newly created files. Old images can remain in the folder because other levels may still reference them.

`src/document.cpp` validates the complete level in memory. Saving writes and closes an exclusive temporary file in the destination directory before requesting replacement by rename. The editor never deletes the original as a fallback. Replacement depends on the filesystem. There is no power-loss guarantee, autosave or crash recovery. `src/document_ui.cpp` handles asynchronous SDL file dialogs and processes results on the UI thread, including file I/O.

### Interface scale and settings

**View → UI Scale → Auto** is the default. Each frame, the editor divides SDL's window display scale by its pixel density to get the scale in window coordinates. Manual percentages (90–200%) multiply that value. On a scale change, the editor reapplies the base style and adjusts the embedded vector font. ImGui handles glyph density through its dynamic atlas. Mouse coordinates stay in window units and SDL_Renderer applies the framebuffer scale once.

ImGui saves navigation preferences, docking, panel visibility and UI scale automatically in `workspace.ini` under `SDL_GetPrefPath("Vortex", "Vortex Editor")`, including on normal shutdown. On first launch the editor can import a docked or repositioned prototype layout from `imgui.ini` in the working directory. It leaves the original file untouched. Three overlapping, undocked prototype panels receive the default layout.

### HiDPI validation

CTest uses a hidden SDL window to check scale changes, font density, mouse-to-framebuffer alignment, docking, settings reload and layout reset. The following hardware checks remain manual.

- On Retina, a conventional display and Windows x64 at 100%, 150% and 200%, check text sharpness and click targets near all four edges.
- Move the running window between displays with different scales. Change the OS scale, resize the window and check menu positioning, tab dragging and divider hit areas.
- Switch between manual zoom and Auto repeatedly. Confirm the original spacing returns. Restart with a custom layout and a hidden panel, then restore the default layout.

## License

Planned: MIT License.

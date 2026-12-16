# Level authoring and variable heights

Start with **File → New** or open the [Vertical Showcase](../examples/VE-016/README.md). Historical v1–v5 files retain their own tools. Use **File → Migrate to automatic copy** for a separate automatic document.

## Navigate the plan

**View → Navigation** selects Automatic, Mouse or Trackpad. Adjust Zoom and Scroll separately between 0.1× and 4×. The horizontal, vertical and zoom inversion switches are independent. **Restore defaults** resets this section. The profile, sensitivity and walking settings live in the workspace preferences. Pan and canvas scale last for the session.

| Input over the 2D canvas | Effect |
| --- | --- |
| Trackpad scroll | Move the plan in both axes, including diagonal and fractional motion |
| Pinch where SDL supplies it | Zoom about the cursor |
| Mouse wheel | Zoom about the cursor, six default steps per doubling |
| Horizontal mouse wheel or Shift + wheel | Pan horizontally |
| Cmd + wheel on macOS, Ctrl + wheel on Windows | Explicit zoom under either profile |
| Middle drag or Space + left drag | Pan until release, even outside the canvas |
| Center | Return to world origin at the current zoom |

Automatic uses SDL touch synthesis and a device name when it identifies a mouse, touchpad or trackpad. Unknown devices default to Trackpad on macOS and Mouse elsewhere. Use an explicit profile for unnamed external mice or precision touchpads. A fractional delta alone cannot identify hardware. SDL 3.4+ can report incremental pinch scale. The editor uses the cursor as the anchor because these events supply no focal coordinates. On builds or devices without pinch events use shortcut + wheel or two-finger scroll with the shortcut held.

The SDL backend sends wheel values to ImGui once. Its horizontal sign is already adjusted. The editor retains the OS scroll direction, applies no additional inertia and uses logical UI coordinates. The map ignores another panel's continuing wheel stream until a 180 ms gap. This heuristic compensates for the absence of a portable momentum phase. A popup, file dialog, focus loss, minimization, view or tool switch, or Escape cancels a navigation capture. Resize, UI scaling and navigation never dirty a level.

On macOS, Cocoa can send pinch events with window ID zero. The editor checks SDL focus and canvas hover, then multiplies the scale increments received in each frame. A pinch that starts over another panel stays outside the map. To diagnose a physical gesture, launch with `VORTEX_EDITOR_PINCH_DEBUG=1` and inspect the `[pinch]` lines on stderr. These show the SDL phase, window IDs, scale, routing decisions, update count, cursor and zoom before and after each batch. Run without the variable to disable tracing.

## Place and reshape geometry

- **G** toggles grid snap. Choose 1, 2, 4, 8, 16, 32, 64 or 128 world units. Hold **X** outside text fields for temporary free placement. The visible grid hides whole subdivisions when crowded. The marker shows the effective target even between visible lines. Existing vertices take priority, followed by nearby projected edges, then a grid point or the free cursor. The capture radii are 8 and 6 scaled UI units. Snap rounding is symmetric around zero. Camera placement uses exact coordinates.
- **W** creates a physical wall with two clicks. **R** draws connected boundaries without a panel. Click the first vertex to close a loop, or press Enter to finish an open chain. Each accepted segment is one edit. Escape drops the pending segment. Pan or zoom between endpoints. The overlay shows coordinates, length and angle. Orange indicates an invalid endpoint or a rejected edit. Final subdivision validation runs on commit.
- **V** selects. Gold highlights the current target, green marks selection and blue shows a preview. Shift targets a region and Alt targets the geometric edge. Drag a shared vertex to move every incident segment. A click below the drag threshold leaves geometry intact. Escape cancels a drag. Use Inspector X and Y and press Enter for exact coordinates.
- Double-click an edge or wall to split it. Right-click for a projected marker and **Insert Vertex**. Inspector offers **Split at midpoint** and **At %** measured from the canonical first endpoint. The percentage must be strictly between 0 and 100. A grid point is usable only on the segment. Insertion falls back to projection when a coarse grid would duplicate an endpoint.
- Select a vertex and use Delete, Backspace, the context menu or Inspector to join two compatible neighbors. A bend can become a straight chord if the resulting topology is valid. Choose the donor edge in Inspector when finishes disagree. Junctions, conflicting open states, collapsed edges and ambiguous reconnections fail without publishing a partial drawing.
- **Make opening** disables a physical panel and keeps its ID, support and both finishes. **Restore wall** reenables it. **Open middle third** cuts a doorway. **Delete physical wall** (Delete with a physical wall selected) or **Forget saved wall** discards the panel while retaining geometry. **Add wall** creates a new panel. **Remove boundary** (Delete on the geometric edge) removes the edge itself. A room can merge with its neighbor or open to the exterior. Resolve a merge's floor and ceiling donors separately. The floor choice includes solidity, lower walls and solid sides. The ceiling choice includes upper walls. A nonpositive combined clearance is rejected.

## Paint a room

Shift-click inside a room. **Walls** describes all active physical sides incident to that region. A single assignment paints the exterior ring, hole rims, subdivided pieces and the region-facing side of shared boundaries in one history entry. Both sides of a partition inside that room qualify. Bare boundaries and saved openings are skipped. The field reads **Mixed** for differing IDs. Assignments are one-time operations. Selecting a room leaves every finish intact.

Select an individual wall to edit **Left** and **Right**. The labels identify the corresponding region or exterior. Left means the left side when walking from the canonical first vertex to the second. Use **Copy left to both** or **Copy right to both** for a uniform panel. The catalog offers thumbnails, names and the active material. A numeric ID without a catalog entry uses a palette color. Floor and ceiling accept catalog images or solid RGB. PNG alpha below 128 cuts holes in vertical images. A cutout in a physical panel still blocks the camera.

Splits keep the stroke's support. Adjacent collinear pieces on that support with compatible bindings share one texture span. A changed finish or bend may start a new fitted span. The image covers the height of each exposed vertical band. Floor and ceiling keep the common world-space repeat period.

## Change elevations

Draw a smaller loop with **R** inside a room. The new region inherits the enclosing face's heights and finishes. With equal heights, two open sides have no vertical strip or collision. Change only the floor finish for a flush inset. A loop made with **W** retains explicit walls.

Select the face, then use **Geometry** in Inspector, including while viewing 3D. Drag **Floor Height** or **Ceiling Height**, or double-click to type. The minus and plus buttons use the snap interval or one unit when disabled. Dragging previews valid heights. Release or finish typing to commit one edit. Escape cancels it. **Reset heights** restores 0 and 64, keeping the solid flag. **Clearance** is calculated. Invalid ranges cannot replace the saved geometry.

| Neighbor relative to an open 0–64 room | Exposed surface |
| --- | --- |
| 0–64 | None |
| 16–64 | Lower wall from 0 to 16 |
| −24–64 | Pit side from −24 to 0, visible from the pit side |
| 0–48 | Upper wall from 48 to 64 |
| 16–48 | Both bands, with a 32-unit aperture |
| 80–128 | Closed on both sides, with each side clipped to its own space |
| Solid | Full facing side with no walkable interior |

**Lower walls** normally come from the higher floor. **Upper walls** come from the lower ceiling. Assigning on the other side, such as inside a pit, also sets an override on each affected shared edge. Alt-select an open boundary to customize a visible band or restore inheritance. **Solid** retains the authored heights and uses **Solid sides**. An active physical panel has priority over the adjacent solid finish. No caps are drawn inside solid volumes. The map uses dashed open edges and distinguishes height transitions and solids by color. One planar face occupies each XY location. Slopes and stacked rooms are outside this model.

## Walk and position sprites

Choose **C**, place the camera and drag to aim, then enter 3D. Click to capture, use WASD and turn horizontally. Escape releases capture. **View → 3D Navigation** controls eye offset (32), body height (40) and maximum step (8). The collision toolbar controls radius (8 by default). A valid crossing needs common vertical clearance at least equal to body height, a floor change within the step limit in either direction and enough horizontal room for the circle. An opening 32 units tall is visible but too low for the default body. A single 16-unit rise needs stairs or a changed step limit.

The camera follows its floor. Eye Z stays inside the interval after a height edit. If a solid or a low ceiling invalidates the current position, reposition in 2D or disable collision to leave it. Free navigation bypasses collision and still follows the local floor. The unbounded exterior uses 0–64 for walking and contributes background only.

**S** places the active sprite. Z is the signed bottom offset from its floor. Moving between regions and raising or lowering a floor preserve that offset. Rendering adds the current floor height. The lowest stable face ID owns an exact boundary point. The exterior uses zero. Solid faces hide their sprites until reopened. Flip X and Flip Y preserve the authored footprint and bottom. Sprites have no collision. The engine clips their visible pixels against walls and horizontal surfaces.

## Level v7

A UTF-8 JSON object has exactly ten root fields. The value of `format` is `Vortex Editor Level` and `version` is the integer 7. The previous encodings for `materials`, `planes`, `spriteResources` and `sprites` remain in force, including relative resource paths, background colors, repeat and sprite Z. The remaining fields describe automatic geometry.

| Field | Required contents |
| --- | --- |
| `next` | High water counters named `vertex`, `edge`, `wall`, `face`, `sprite`. Decimal strings. Zero indicates exhaustion. |
| `vertices[]` | Positive decimal-string `id` and a finite two-number `xy` pair. |
| `edges[]` | Positive `id`, canonical vertex IDs `a` and `b`, nullable `wall` and required `overrides`. One edge per normalized atom. |
| `wall` | Null for a bare boundary. Otherwise positive string `id` and `support`, unsigned 16-bit `material` on the left and `right` on the right, and boolean `active`. The support may outlive its first fragment. |
| `overrides` | Exactly `lower`, `upper`, `solid`. Each is null for inheritance or a 16-bit vertical finish ID. |
| `faces[]` | Positive string `id`, directed `anchor` with `edge` and `from`, plane objects `floor` and `ceiling`, finite numeric `floorHeight` and `ceilingHeight`, boolean `solid`, and 16-bit `lower`, `upper`, `sides` IDs. The anchor traverses the outer loop with the bounded face on the left. |

Object IDs are unsigned 64-bit decimal strings with no leading zeroes. Heights are absolute doubles from −1048576 to 1048576 with ceiling strictly above floor, including when solid. Solidity never depends on a sentinel height. Planes keep their existing color and nullable catalog material rules. A vertical material number may deliberately select a fallback palette entry.

On loading v6, each face gets 0–64, non-solid, and vertical defaults of zero. Both panel finishes take the old material. IDs, open states, support groups and resources survive. Opening performs no writes. Explicitly saving an automatic document writes v7. Use Save As to keep the older file. Versions 1–5 keep their previous save and migration rules. Reconstruction validates the complete temporary graph, anchors, references, counters and materials before replacing the active document. Only authored data is serialized. Prepared regions, derived bands, masks, camera, GPU objects, viewport preferences, selection and history stay transient. Saving retains the adjacent temporary file and safe replacement procedure described in the [README](../README.md).

## Manual acceptance

1. On macOS use a trackpad and a separate mouse. Try Automatic and both explicit profiles, switch natural scrolling in system settings, check both diagonal directions, fractional slow motion and momentum through panel boundaries. Start on Inspector, Resources, a combo, modal, floating dock, toolbar and status bar. Only the intended panel should move. Check pinch around an off-center vertex and Cmd + wheel.
2. Start a pan during a wall, leave the canvas and release. Repeat with Escape, a focus change, minimize, a file dialog and switching to 3D. Check the original world anchor and unchanged history. Try G and X on negative coordinates and a coarse diagonal.
3. Draw a concave room, split its wall twice, bend a fragment, paint opposite sides and undo a collective paint. Insert a coplanar region, raise it, lower the ceiling, make it solid and undo. Type an invalid Z and cancel. Save a copy, reload and inspect the same openings and sprite offsets.
4. On Windows x64 check a detented wheel, high-resolution wheel, horizontal tilt, middle drag, Space + left drag, Shift + wheel and Ctrl + wheel. Repeat with a Precision Touchpad in both scrolling directions. Move between 100%, 150% and 200% displays and check cursor anchors and dock capture.
5. On each GPU platform run PreviewGPU, ShowcaseGPU and engine scene residency. On Windows repeat with Direct3D 12 and Vulkan, with the appropriate DXC build and driver selected. Require the effective device in the viewport. Exercise CPU → GPU → Automatic after resize, import and reopening. Record skips and fallback separately. Compare the grille, step edges, pit sprites and the underside of the low ceiling.

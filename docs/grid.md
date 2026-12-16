# Adaptive grid and precision editing

Choose **View → Grid Settings** in the editor. The panel can float or dock. The toolbar has a Snap switch, an interval menu and a cell size menu. The bottom bar shows the displayed spacing on both axes, the drag mode, the chosen precision and zoom. **Center** returns to the grid origin. Panning, cursor-anchored zoom and Fit Level leave the grid in world space.

## Choosing the scale

**Automatic** uses the coordinates supplied by the provider. The editor scales native cell spacing by the same factor as the drawing (64 divided by the source wall height). It converts the origin once, including a Y reflection for downward-positive sources. The initial display divides a native cell into four and offers eighth-cell movement precision.

For a map without a cell grid, the editor analyzes distinct coordinates from the immutable source boundaries on each axis. It uses drawing vertices or object positions when needed. It scores observed increments and common binary and decimal steps with a floating-point tolerance. A fine step explains at least 99% of distinct coordinates when possible. A more widely spaced pattern shared by at least half the coordinates can determine the visible cell size. A sparsely sampled axis can share the other axis's visual period if at least four coordinates and one third of the distinct values support it. The two axes can differ. The finer step supplies the common snap pitch. The fallback uses the provider scale. An inferred lattice is an estimate. Irregular artwork can always be moved by relative increments or freely. Detection never writes coordinates.

Fresh drawings and older non-game documents keep a 32-unit factory grid. **Manual** lets you set a square cell or independent horizontal and vertical spacing. The origin controls both axes and absolute grid placement. Type values and press Enter. Cell dimensions and snap interval accept 0.000001 through 1,000,000,000 world units. The origin supports either sign up to an absolute value of 10¹⁵. Subdivisions and the major line period each accept 1 through 128. The major period counts cells.

Adjust visibility, both axes, adaptation, line opacity and four RGBA colors under **Colors**. Adaptive display skips whole subdivisions and cells when crowded. Even fixed spacing culls subpixel lines. Dots show absolute snap points when they fit. Neither the displayed spacing nor the framebuffer pixel ratio changes the chosen interval.

- **Restore level grid** restores the import or drawing preset.
- **Restore defaults** applies your current workspace preset to the open document.
- **Use as my defaults** saves the current profile in the workspace. Automatic profiles derive spacing, origin, subdivisions and initial relative precision again for each import. Use Manual to reuse fixed values.
- **Reset my defaults** restores the workspace factory preset. Use **Restore defaults** to apply it immediately.

## Placement and movement

**G** toggles all snapping. Hold **X** outside a text field for temporary free placement or motion. The camera tool remains independent. **Absolute grid** rounds placement relative to the configured origin. Half steps round away from that origin. **Relative moves** takes precedence during a drag. Imported maps start in relative mode. For example, an object at X = 10.375 moves to 18.375 after one positive 8-unit increment. Each preview uses the committed position and the displacement from the original grab. Unmoved axes retain their exact values.

Enable any combination of vertices, segments, midpoints, intersections, horizontal alignment and vertical alignment. **Capture these targets while moving** opts a drag into geometric capture. Leave it off to preserve the original offset near other geometry. Alignment is independently selectable. Capture uses 1–64 logical pixels, with 8 as the default. Picking retains its own stable handle and edge radii. Zoom in to reveal individual handles in a large imported map.

1. Existing vertices and junctions have priority. Automatic drawings already contain the junctions where lines cross. Legacy wall crossings are computed locally.
2. Midpoints take precedence over segment projections. A grid point exactly on a candidate edge can win within the capture radius.
3. Otherwise each active alignment axis can match the starting anchor or an eligible nearby coordinate. Remaining axes use the lattice or the free position. The diamond, highlighted segment, target label and guides show the result.

In automatic and imported drawings, drag an edge to move both endpoints. Drag one vertex to update every incident edge. Cmd-click on macOS or Ctrl-click elsewhere toggles vertices, wall endpoints and objects in a group. Drag any member to move the group once. Selecting an edge adds its two endpoint IDs. Shared IDs move once. Escape cancels the gesture and clears the group. Legacy documents retain their individual wall, polygon and sprite tools. Use migration to work with shared automatic vertices.

A click below the drag threshold leaves coordinates intact. One release makes one history entry. Topology changes that collapse geometry or introduce ambiguous connectivity are rejected. Inspector X/Y fields, including **Endpoint coordinates** on an automatic edge, accept double-precision coordinates independently of Snap.

## File format

Files with custom settings use `.velevel` v9. The root keeps the existing content fields and adds an `editor` object. Its `contentVersion` selects the original content schema (1–8), `initialGrid` stores the level preset and `grid` stores the current settings. The native `game.grid` continues to describe the immutable source. Each editor preset contains the following keys.

| Purpose | Fields |
| --- | --- |
| Lattice | `auto`, `width`, `height`, `x`, `y`, `subdivisions`, `major` |
| Display | `visible`, `axes`, `adaptive`, `opacity`, `minorColor`, `majorColor`, `axisX`, `axisY` |
| Editing | `snap`, `interval`, `radius`, `absolute`, `relative`, `vertices`, `segments`, `midpoints`, `intersections`, `horizontal`, `vertical`, `captureMoves` |

All properties are required. Colors contain four normalized channels. Invalid data fails before replacement of the active level. The same validated profile is stored under `Grid=` for user defaults in `workspace.ini`. A malformed workspace profile leaves the defaults intact. Snap indices, transient selections, guides and camera controls stay outside the file.

Uncustomized documents retain their content version and use automatic detection or the current workspace preset on load. A custom preset inherited from the workspace starts clean and is included on save. Grid changes participate in the save prompt independently of geometry history. Returning to the saved settings clears that difference. Older builds require a copy without v9 metadata. Never overwrite an original to test compatibility.

## Regression checks

Run CTest including **GridPrecision**, **EditorUI**, **GameImport**, **Documents**, **Regions** and **Sprites**. Run the [provider tests](ve017.md) in a private scratch directory. On each display scale, drag a fractional endpoint from slightly off center. Cancel, repeat with X, undo, redo and compare coordinates. Change the grid while zoomed out, zoom back in and verify the pitch and phase. Check diagonal scrolling, pinch and mouse-wheel focus over both the viewport and the floating settings panel. Reopen a customized copy under a different workspace preset.

# Doors

## Authoring

Use a new automatic document, a migrated copy or a game import. Press **D**
and click two endpoints. The tool shares the Wall placement query, grid,
trackpad navigation, **G** toggle and temporary **X** bypass. Escape drops
a pending stroke. To insert a door into a continuous wall, create vertices
at both jambs, select the middle fragment and choose **Convert to Door**
from Inspector or the context menu. This preserves both finishes and uses
the adjacent vertical opening as its initial dimensions.

Press **V** and click the frame to select the door. The yellow or green
stroke is the moving leaf. The blue line is the closed frame. Arrows mark
retraction, arcs mark hinges and shaded paths show rigid travel. A square
marks a frame animation. Red-orange indicates a lock. Alt targets an
underlying edge and Shift targets a region. Drag the frame to move its
vertices together or move an endpoint. Shared vertices remain connected.
A multi-edge door must stay straight. Use Geometry to reshape all fragments
at once. Crossing or inconsistent geometry is rejected atomically.

**Duplicate** offsets an independent copy by one snap interval along the
left normal. The copy keeps the art and settings and drops the original
source reference and clock group. **Delete Door** leaves an opening and
the saved inactive panels. **Convert to Wall** restores fixed panels with
the current front and back finishes. Where two imported mechanisms share a
frame, Inspector can switch between them. To turn that span into a fixed
wall, remove the other mechanism first. Undo and Redo restore the original
bindings. A selection or playback command leaves the save point intact.

## Inspector and preview

Confirm numeric input with Enter. Escape cancels an uncommitted input.
Invalid configurations leave the last valid drawing in place.

- **Geometry** accepts exact XY endpoints, width, bearing in degrees,
  thickness, absolute bottom and top and a pivot fraction from start to end.
- **Movement** selects horizontal, vertical, either double slide, hinge,
  displacement or a sequence of material frames. A slide travel of zero
  uses the full opening, divided between the leaves. Translation uses
  signed X, Y and lift. Open and close rates are fractions of full travel
  per second. Maximum is a percentage. Automatic wait uses seconds. Choose
  Stop and retry, Reverse or Ignore for obstruction.
- **Appearance** binds front (right of the directed frame), back, edge,
  top and underside. The edges and caps require thickness. Use Repeat U/V
  for scale, Mirror U for horizontal orientation and normalized U/V offsets.
  Texture cutouts follow a material's existing binary mask. A sequence uses
  Front and Back for its first frame and a shared binding for each later
  frame. It keeps a physical panel until fully open.
- **Behaviour** sets the initial phase and fraction, manual, proximity
  and external triggers, range, lock and an opaque access condition.
  Nonzero group IDs synchronize leaves. The first door in stable ID order
  supplies the group clock. Use **Select leader** to change its timing.
  Group 0 is independent. Provider properties remain available as metadata.
- **Audio** assigns one of five built-in procedural cues or silence to
  opening, closing, travel and denied access. Test auditions the selected
  cue. The preview mixer uses linear distance attenuation in 3D and full
  configured gain in 2D. Moving cues pulse every quarter second. No original
  audio assets are required.

**Open**, **Close** and **Toggle** address the preview directly. Press
**Pause** to hold it. The slider seeks and pauses, clamped to maximum.
**Reset** restores initial state. Scrubbing deliberately bypasses the
simulation sweep. **Grant preview access** supplies temporary clearance for
conditional or locked requests. **Send external trigger** tests the enabled
external route. In 3D click to capture, move with WASD, press **E** to toggle
the nearest manual door in range and Escape to release. Proximity uses the
camera body in 3D. Collision follows the actual XY and Z of each leaf.
Native decorations lack reliable collider bounds. Authored sprites act as
cylinders from their floor-relative base, with radius min(8, height/4).
Static jambs are allowed to contain retracting leaves. The preview checks
the camera and these cylinders for obstruction. It does not run native AI,
scripts, inventory checks, door-to-door physics or wall destruction.

## Provider mapping

The editor consumes the optional typed field on a Vortex World dynamic.
It maps native height and Y direction once, keeps endpoint order, swaps
faces on Y inversion and retains the source record. A provider with the
same bindings requires no host branch. The engine supplies continuous
poses and sweep queries. Each game's discrete simulation remains authoritative
for game-specific timing, movement permission, interaction and sound.

| Source | Mapping and limits |
| --- | --- |
| In Extremis | Paired sides, state index, word, lock and phase thresholds. Visible travel uses the nominal half PIT rate over 60 phases. The separate passage threshold and crossing refresh remain game rules. |
| Wrath of Earth | Axis or diagonal panel frame, linked drives, previous and head IDs, flags, sound keys and travel. Split geometry or successive material frames. The continuous approximation uses eight 30-tick samples. Where a native sequence ends at the slot bank boundary, the available frames span the preview stroke. |
| Zero Tolerance | Centerline and both mirrored fragments form one double slider. Marker and cell remain attached. Four steps at twelve steps per second. Native alarm overrides and cell occupancy stay in the provider's game. |
| Synthetic | Independent vertical double shutter with nonzero thickness and negative bottom, alongside an untyped dynamic. |

## Document v10

A v10 JSON root adds `baseVersion` (7, 8 or 9), sets `version` to 10 and
stores `doors` as pairs of stable unsigned ID and record. The base document
still owns vertices, split boundaries, dormant fixed panels, regions,
materials, sprite references, optional game snapshot and optional grid.
Keep the adjacent textures directory with the document.

The ordered fields below correspond to `src/game_document.cpp`. Points are
XY pairs. Angles on disk are in radians. All indices into a source snapshot
are zero-based. The first integer of each enum is zero.

- Door record — spec, A vertex, B vertex, edge IDs, five material IDs
  (front, back, side, top, bottom), repeats U/V, offsets U/V, mirror, cutouts,
  four cue indices, volume, audible distance, nullable source dynamic index,
  subsequent frame material IDs.
- Spec — A and B points certified against the graph, bottom, top, thickness,
  motion (horizontal, vertical, horizontal pair, vertical pair, hinge,
  displacement, sequence), reverse, distance, pivot, angle, XY offset, lift,
  drive.
- Drive — opening and closing rates, maximum, wait, initial fraction,
  automatic, locked, manual, proximity, external, radius, condition, group,
  obstacle response (stop, reverse, ignore) and initial state (closed,
  opening, open, closing, locked, obstructed).
- Typed source dynamic — the existing seven v8 fields followed by the
  original spec in source units and source frame material indices. Source
  slots and the working copy remain independent, including after deletion.
  Untyped dynamics retain the seven-field layout.

Earlier files continue to use their existing loaders. Old untyped game
copies keep their saved panels and links. Reimport original media into a
new document for provider-supplied mechanisms. Opening a document writes
nothing. Playback, access grants, obstacles, caches and selection are
transient. Saving uses the existing replacement and resource checks.
The decoder checks numeric bounds, enum values, record lengths, uniqueness,
source identity, graph incidence and continuous frame coverage.

## Regression commands

Build with [matching providers](ve017.md#build-with-providers), then run

```sh
ctest --test-dir build --output-on-failure
build/DoorPreviewTests examples/VE-018/DoorShowcase.velevel --gpu build/door-captures
```

The GPU test requires an actual GPU backend. It reads back diagnostic
frames, compares six doors at three poses, checks visible change and times
60 moving frames. Use `--cpu` in the same position for a CPU-only build.
`GameTests` takes the provider name, media path and a scratch folder and
exercises all levels including per-door editing and undo. `GamePreviewTests`
accepts the same arguments and an optional one-based ordinal.

[Validation notes](ve018-validation.md) record the audit, level inventory,
measurements and remaining platform checks.

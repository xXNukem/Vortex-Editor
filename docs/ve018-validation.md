# VE-018 integration review

16 December 2026. macOS arm64, SDL 3.4.22 and Metal. The SDK manifest SHA-256
is `f6dc5a7b9034f77ad1226e1f772aa3049d3f17f414db94a52484057c3a514046`.
All three installations matched 233 source entries. The Git pin records
the ARCH-022 base pending a published revision. Local inputs and build
outputs remain separate.

## Ownership review

| Boundary | Evidence and decision |
| --- | --- |
| World geometry | Core owns phase, speed, travel, grouping, pose, overlap and the swept cylinder query. Playback can be consumed without the renderer or SDL. |
| Native mechanisms | In Extremis retains the paired-face and packed-counter path. Wrath of Earth retains sampled panel groups, pressure and timing, slot resolution and scripts. Zero Tolerance retains forced openings and the occupancy table. The adapters reuse these authorities and translate closed frames into the optional World record. |
| Rendering | Vortex prepares visible faces and horizontal caps. CPU workers and GPU wall execution share depth-ordered runs. The editor promotes full opaque untransformed faces to the existing dynamic ray set when the scene has uniform heights. Motion never edits the planar graph or static grid. |
| Authoring | The host owns shared vertex IDs, dormant panels, history, links, access overrides, frame controls, generated preview sounds and storage. Native materials remain catalog references. |
| API adoption | The independent inspection target, external synthetic binding and generic editor import use the same installed headers. A provider-free build reads each of the four edited examples with its local resources. |

The ownership review under VORTEX-ARCH-001 and ARCH-022 is **COMPLIANT**.
The discrete game policies and normalized tool preview have different
clock semantics. Their shared geometry and sampled motion services remain
in Vortex. See [the workflow and limits](doors.md).

## Inventory and tests

| Provider | Levels | With doors | Doors | Locked | Material sequences |
| --- | ---: | ---: | ---: | ---: | ---: |
| In Extremis | 30 | 30 | 673 | 14 | 0 |
| Wrath of Earth | 12 | 12 | 652 | 138 | 145 |
| Zero Tolerance | 41 | 36 | 384 | 3 | 0 |
| Synthetic | 1 | 1 | 1 | 0 | 0 |

Counts represent editable source mechanisms. Linked leaves can share
one clock. Opposite views of the same portal form one door. Two distinct
bindings in a single span retain independent identities. A source
sequence in Wrath of Earth level 8 reaches the end of the populated
slot range after four frames.

Each run imported and reopened the 84 snapshots, verified resource bytes,
a stable second save, unchanged graph, custom grid and metadata. The test
selected, activated, sampled, closed, edited and undid each door. It also
redid and round-tripped a changed mechanism in each level with doors.
Separate tests covered an empty drawing, conversions, numerical changes,
splits, cancellation, invalid files, obstruction, actual ImGui key and mouse
events, camera collision and audition through an SDL dummy device.

| Build | Engine | Independent | In Extremis | Wrath | Zero | Editor |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Release CPU | 55 | 2 | 79 | 86 | 31 | 11 |
| Release GPU | 60 | 2 | 83 | 106 | 33 | 14 |
| ASan and UBSan CPU | 55 | 2 | 80 | 86 | 31 | 11 |

All listed cases passed. The separate CPU build with the provider registry
disabled passed another 11 editor tests. clang-tidy used the engine checks
on 29 translation units and the related headers. No selected diagnostics
remained. No Windows, Vulkan, Direct3D or physical audio-device result is
claimed. The editor's interactive camera, CPU and Metal comparison covers
the showcase and representative views, independent of the full import loop.


## Visual and performance measurements

All three first-level entry images at 768 × 432 matched the prior Release
Metal captures pixel for pixel. Current CPU and Metal also matched at the
three entry points. A close view during travel differed in 1, 69 and 0
pixels respectively. The 18 comparisons in Door Showcase (closed, 47%,
fully open for each type) differed by at most 95 of 360,000 pixels.
CPU sampling uses doubles and GPU column projection and texel coordinates
use floats. Edge and texel decisions can change a whole RGB value at a
sample boundary. The comparison counts changed pixels without a per-channel
tolerance. Each nonzero travel test also has to visibly change the image.

Each game entry below uses the mean of two run medians in milliseconds.
Each run measures 30 rotating views at 768 × 432 without readback in the
timed interval. GPU update includes host preparation and command submission.
It is not a GPU timestamp. Native presentation includes the entire workspace
and display pacing at approximately 1716 × 1442 scene pixels.

| First level | CPU before → after | Metal before → after | Native present before → after |
| --- | ---: | ---: | ---: |
| In Extremis | 1.61 → 2.03 | 0.42 → 0.72 | 16.67 → 16.64 |
| Wrath of Earth | 4.47 → 6.52 | 7.02 → 7.17 | 16.54 → 16.62 |
| Zero Tolerance | 0.57 → 0.59 | 0.49 → 0.55 | 16.62 → 16.66 |

The increased CPU time in the first Wrath pair prompted a second comparison
with run order reversed. The two-run means were 6.51 → 6.87 ms CPU and
7.12 → 7.03 ms Metal. A single set of samples cannot establish the exact
overhead. Dynamic leaves add work per ray. Closed full-height opaque faces
qualify for the ordinary dynamic ray pass. Transformed UVs, thickness caps
and partial heights require additional contacts and depth runs.

Door Showcase moved the hinge over 60 samples at 800 × 450. In the
GPU-enabled build, update and submission measured 0.83 ms median and
0.88 ms p95 on CPU, 0.72 ms median and 1.04 ms p95 on Metal. The CPU-only
executable using its SDL presenter measured 5.65 and 6.63 ms respectively.
The native Metal workspace measured 16.68 ms median and 16.89 ms p95 with
presentation. These results are close to 60 Hz and do not guarantee a
16.67 ms upper bound. No automatic resolution changes were used.

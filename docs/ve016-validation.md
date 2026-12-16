# VE-015 and VE-016 validation

## Build identity

The baseline used editor `831b305da42370bd7df0114dc0d882123d3bd255` with the VE-014 reference to engine `ff82b85eeefd87801625bf3c86aae8f30bf57dd7`. The latter produced SDK fingerprint `f8a1c6868c9693b1e1426855e344ada5ae8cb4dee5c7588d15f5fd72d9467a74`. The local engine extension produced `a6fad8c393498a5110328832539b0e3a5764004f6b260af2b58b4ea3f8be69c5` for both CPU and GPU packages. The new Git reference is pending. The manifest covers shipped source inputs, not every test or document.

Local runs used an Apple M5, macOS 26.6.2 arm64, Apple Clang 21, CMake 4.4.4, SDL 3.4.22 and the existing Dear ImGui docking submodule at `8e37352da450748cb038ea9f80b5d320be070ac2`. No dependency revisions were advanced. Metal ran on the SDL GPU device. All measurements below describe this machine and these scenes.

## Reproducing the build

Start in the editor checkout with a matching engine sibling. Use a fresh build directory per mode. Supply the local SDL3 prefix and nlohmann_json source directory as needed. For the CPU variant change both GPU switches to OFF and the output directory to a separate prefix. Do not mix static libraries from different installations.

```sh
out="$PWD/build/ve016/gpu"
cmake -S ../VortexEngine -B "$out/engine" -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_INSTALL_PREFIX="$out/sdk" -DVORTEX_ENABLE_GPU=ON \
  -DVORTEX_BUILD_RENDER_BENCHMARK=ON -DBUILD_TESTING=ON
cmake --build "$out/engine" --parallel
cmake --install "$out/engine"
ctest --test-dir "$out/engine" --output-on-failure
manifest="$out/sdk/share/Vortex/VortexSourceManifest.txt"
(cd ../VortexEngine && shasum -a 256 -c "$manifest")
shasum -a 256 "$manifest"
cmake -S . -B "$out/editor" -DCMAKE_BUILD_TYPE=Release -DVORTEX_EDITOR_GPU=ON \
  -DVortex_DIR="$out/sdk/lib/cmake/Vortex" \
  -DVORTEX_EDITOR_EXPECT_FINGERPRINT=a6fad8c393498a5110328832539b0e3a5764004f6b260af2b58b4ea3f8be69c5
cmake --build "$out/editor" --parallel
ctest --test-dir "$out/editor" --output-on-failure
"$out/editor/VortexEditor" --isolated --preview -222,0,0 examples/VE-016/VerticalShowcase.velevel
```

All 213 manifest entries matched in each SDK. The fingerprint guard rejected a deliberate configure against the baseline. A separate CMake client compiled and ran the public vertical regions example against both installations. The default editor build remains CPU. The workspace selector permits CPU, GPU and Automatic. A skipped GPU device test or CPU fallback is never hardware evidence.

## Executed tests

| Suite | Release CPU | Release with GPU |
| --- | ---: | ---: |
| Vortex Engine | 47/47 | 52/52 |
| Vortex Editor | 7/7 | 9/9 |
| InExtremisPort | 46/46 | 47/47 |
| WrathOfEarthRE | 84/84 | 104/104 |

The original GPU-enabled Release baseline passed 51 engine and seven editor cases. Final suites had no skips. Tests include the installed room, indexed paths, scene residency, rendering workers, audio, input, presentation, geometry, masks, sprites, historical versions, v7 validation and recovery. The GPU-specific showcase switches backends, checks the effective renderer, walks both staircases and checks the raised gallery. Other UI tests intentionally run with a regular SDL renderer.

The editor tests also inject SDL and ImGui events including fractional wheel sequences, gesture increments, focus loss, panel ownership, Space drag, camera anchors, scale changes and 3D transitions. The region test operates the Inspector while the 3D view is active, cancels and commits separate height drags and undoes the latter. It double-clicks a shared panel and joins the vertex with Backspace. Geometry and document tests cover reversed loops, material donors, failed joins, v6 reconstruction, asymmetric v7 finishes, solid state and saved openings.

The Debug ASan and UBSan GPU-enabled build passed all 52 engine and nine editor tests. The standalone client builds initially lacked sanitizer link flags. They passed when CXXFLAGS and LDFLAGS propagated the same sanitizers. Debug also caught an invalid synthetic double-click timeout in a new UI test. The test now uses the normal ImGui timing. Release warning builds used `-Wall -Wextra -Wpedantic`. The project clang-tidy profile reported no unsuppressed diagnostics across the changed translation units.

For integration, the separate Extremis builds set `EXTREMIS_USE_INSTALLED_VORTEX=ON` and selected the installed package. The separate Wrath builds supplied the local engine through `FETCHCONTENT_SOURCE_DIR_VORTEX` and reused the existing YMFM source. Both Wrath configurations reported the expected source fingerprint. No consumer source, submodule or pinned revision was changed. No game-specific vertical movement rules were introduced.

## Timing

The common scene comparisons used four alternating-order pairs. Each editor run warmed up five frames and timed 80 rotating frames per case at 1280 × 720 without presenting. Values are medians of run medians in milliseconds. CPU includes the streaming texture update. GPU includes command preparation, submission and an explicit device idle wait. These are elapsed times, not GPU timestamp queries.

| Scene | CPU before | CPU after | Metal before | Metal after |
| --- | ---: | ---: | ---: | ---: |
| Empty | 0.429 | 0.430 | 0.419 | 0.502 |
| Four walls | 0.576 | 0.579 | 0.631 | 0.630 |
| 199 segments, 66 faces | 1.280 | 1.293 | 4.242 | 4.328 |
| Passage v6 | 1.723 | 1.722 | 1.875 | 1.861 |

The empty GPU case has high relative noise from waiting on a tiny submission. Baseline medians ranged from 0.249 to 0.549 ms and final medians from 0.329 to 0.611 ms. The larger segmented case added about 0.086 ms on Metal. The median peak process RSS for the same workload went from 1299.4 to 1299.6 MiB, including SDL and device allocations. Adding a partition during the growing subdivision went from 69.2 to 67.3 microseconds. A plane change at 66 faces went from 0.75 to 1.13 microseconds including history and comparison of the larger face state. It retains the prepared subdivision.

For the separate CPU engine benchmark, run `vortex_render_benchmark time 90 dense 4`. Short 15-sample runs showed large inconsistent swings at intermediate sizes. Four alternating pairs with 90 samples per resolution, excluding negative warmup indices, gave pooled median total times of 0.431 → 0.431 ms at 1280 × 720, 0.731 → 0.731 ms at 1920 × 1080 and 4.455 → 4.492 ms at 3840 × 2160.

Vertical Showcase has no equivalent baseline file. The first implementation visited all regions for each elevation. Restricting interval queries to the elevation group reduced the development 720p GPU median from 15.30 to 6.47 ms. Final measurements include the finished fixture.

| Preview size | CPU median / p95 | Metal median / p95 |
| --- | ---: | ---: |
| 1280 × 720 | 2.60 / 2.78 ms | 6.57 / 7.01 ms |
| 1716 × 1442 | 5.98 / 8.88 ms | 11.64 / 12.02 ms |

A separate 100-frame test drew the entire workspace with VSync disabled and waited for the device after presenting. The 2880 × 1612 framebuffer contained a 1716 × 1442 preview. The median and p95 were 8.29 / 9.13 ms for panning the plan, 8.97 / 10.38 ms for the CPU preview and 12.41 / 13.89 ms for Metal. Median submission, presentation and final wait took 8.01, 3.13 and 3.90 ms respectively. These measurements exercise the existing pixel policy, without reducing quality to meet a timing target.

Batched synthetic authoring queries over 964 edges, 644 vertices and 321 rooms took 12.18 microseconds for hover, 0.080 for point location, 35.62 for a collective wall assignment and 89.85 for a height change plus collision refresh. The corresponding showcase values were 0.84, 0.056, 1.88 and 3.72 microseconds. A pan transform alone took about 0.003 microseconds. A separate hover index was unnecessary at these sizes. Larger drawings and many distinct visible heights still merit profiling.

## Image checks and limits

- Eight poses in Passage v6 at 960 × 540 and 427 × 361 produced identical output to the original build within each backend. The combined CPU and Metal bytes had SHA-256 `e72d1e1c5963cfcf14bf7ae594f0958a4f5724f13baca97152aae13b101683f0` before and after.
- All 28 new engine comparison frames matched every RGBA byte on Metal. No tolerance was added. The tests include open, solid, disjoint, raised, sunken and restricted spaces, masked walls and flipped sprites.
- In the textured showcase at 960 × 540 the eight Metal readbacks differed from CPU at 224, 3, 7, 596, 5, 1, 298 and 3 pixels respectively. That is 1137 of 4147200 samples, about 0.0274%. The largest single channel difference was 212 at a high-contrast texel transition. This is a diagnostic comparison, not an exact match.
- Repeating the same poses with solid-color planes in memory reduced the differences to 326 pixels. Of these, 317 differed by one channel level at most. The other nine lay exactly on the same projected wall and ceiling junction in the first pose. Device sampling and D32 depth ties can choose a different texel or surface from the CPU's double-precision evaluation. No test threshold was relaxed. The renderer does not read back the normal preview.

Actual hardware evidence covers Metal on this Mac. Synthetic events do not establish the subjective feel of a physical trackpad, inertia, pinch recognition or mouse wheel. SDL may lack device identity. Windows builds, Direct3D 12, Vulkan, physical devices, display transitions and the manual dialog and docking matrix remain pending. See the [manual checklist](authoring.md#manual-acceptance).

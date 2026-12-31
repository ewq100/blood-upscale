# Visibility from ordinary renderer inputs

Earlier standalone refinement. All measurements below are software Vulkan, Mesa 25.0.7-2+deb13u1 llvmpipe, LLVM 19.1.7, 256 bits. No physical adapter was available.

**Decision.** Keep the estimator as an opt-in for moving views. Set `visibility:true` in [Config](API.md) and leave `Inputs.reactive` unset. The six upstream modules, external mask path and default behavior are unchanged. The extra compute pass costs work. The resource count remains 18 and logical buffer and texture payload does not increase.

![A moving boat with the input-based estimate on the right](evidence/scale/estimate.png)

## What the estimate can see

[The shader](upscale/shaders/visibility.wgsl) uses current RGB, positive view depth, unjittered motion, the existing projected minimum-depth buffer and previous reconstructed color. Current motion is scaled to UV using the declared per-axis multipliers. A nearer projected sample at the prior position suggests an occluder has moved away. Color disagreement in the upstream history domain sets the rejection strength. The scatter lookup uses input coordinates. The color lookup adds the current jitter to reach the unjittered display grid.

The estimate clears on reset or out-of-bounds reprojection. It ignores motion under 0.05 input pixels and depth separations below 4%. This favors stable static edges. It can miss stationary backgrounds behind an independently moving object. Thin features, invalid motion, depth slopes, transparency, vertical motion and non-horizontal camera movement need more coverage.

The visibility pass runs after shading-change reads previous luma and before accumulation. It overwrites that spent R32F luma slot. The other luma slot retains the current frame. The next frame will overwrite the spent slot before using it as history. The depth scatter is still valid here because depth-clip clears the **other** scatter buffer. Neither the analytic hint texture nor the comparison shader's reveal labels are bound to this pass. The fixture keeps its dummy hint texture at strength zero to match allocations.

## Quality at 67% per axis

Matched 14-frame boat and pan sequences use stationary frames 0–3, six 5.75-unit camera steps at 4–9, stationary recovery at 10–12 and a reset on frame 13. The boat advances 40.25 design units per step. The same shader renders the independent native four-sample average, unjittered linear bilinear comparison and jittered input. [Measurement definitions](RESULTS.md) apply. The native image has zero error against itself by construction. Lower is better. Each triple below shows bilinear / default / estimate in 8-bit RGB levels. Reveal values are weighted by the number of newly visible pixels.

| Display | Motion MAE | Reveal MAE | Change in signed error during motion |
|---|---|---|---|
| 1920 × 1080 | 2.795 / 2.359 / 2.253 | 4.323 / 8.308 / 4.834 | 2.430 / 2.568 / 2.485 |
| 2560 × 1440 | 2.139 / 1.889 / 1.802 | 3.267 / 6.521 / 3.663 | 1.972 / 2.038 / 1.963 |
| 3840 × 2160 | 1.414 / 1.288 / 1.228 | 2.202 / 4.619 / 2.590 | 1.408 / 1.442 / 1.386 |

The estimator reduces reveal error **41.8–43.9%** and whole-frame error **4.5–4.7%** against default. Bilinear still leads on newly visible regions. The original [pmndrs core](https://github.com/pmndrs/upscaler/tree/eb9324936b0b36e2f69a0bf9568e45be07b1958d) on Dawn matched default on all 42 packed-frame hashes. See [the independent host](reference/scale.mjs). This covers the compared 8-bit planes, with no claim of float equality or official AMD equivalence.

| Display | Stationary flicker, both | Post-stop flicker, default → estimate | Recovery MAE, default → estimate |
|---|---:|---:|---:|
| 1080p | 0.9592 | 0.1824 → 0.1887 | 2.314 → 2.198 |
| 1440p | 0.7237 | 0.1406 → 0.1427 | 1.858 → 1.758 |
| 2160p | 0.4920 | 0.0943 → 0.0959 | 1.265 → 1.200 |

Stationary flicker uses consecutive residuals on frames 1–3 and post-stop uses 11–12. Both native and bilinear are static on those intervals. Default and estimate match exactly on stationary startup and cut frames. Post-stop flicker increases by at most 0.0063 levels here. These short windows are useful regression probes, not general perceptual qualification.

### Rejected alternatives

In the [30-frame trials](evidence/scale/trials), odd trial numbers are boat, even are pan. First removing the motion threshold (1/2) raised boat stationary flicker from 0.434 to 0.658. Then lowering the color smoothstep limits from 0.025–0.10 to 0.005–0.025 (5/6) reduced boat reveal MAE to 8.929 but worsened motion residual change from 4.155 to 4.181 and post-stop flicker from 0.295 to 0.303. Both variants were dropped. The retained 960 × 540 results are [boat](evidence/scale/boat-960.csv) and [pan](evidence/scale/pan-960.csv). Boat reveal MAE goes from 14.267 to 9.163 and pan from 14.338 to 9.130. The older analytic hints scored 8.628 and 9.002. The figure above uses the new estimator on frame 16.

## Resource lifetime

Values are requested bytes from actual handles and device creation descriptors. The native fixture includes four textures, a uniform and both packed comparison buffers. Native resize measurements start with the preceding size (960 × 540 before 1080p), while the fixture is already at the destination size. The source and destination library resources coexist during replacement.

| Input | Upstream core | Native core, either mode | Fixture | Library overlap | Overlap + fixture |
|---|---:|---:|---:|---:|---:|
| 1286 × 724 | 123,920,841 | 112,747,817 | 72,111,984 | 140,940,490 | 213,052,474 |
| 1715 × 965 | 220,296,449 | 200,436,493 | 128,193,048 | 313,184,310 | 441,377,358 |
| 2573 × 1447 | 495,619,065 | 450,941,237 | 288,420,792 | 651,377,730 | 939,798,522 |

[Native counters](evidence/scale/native.log) return to zero at every close. CPU comparison arrays add 24 bytes per display pixel during measurement, outside this GPU resource accounting. Driver metadata, transient views, pipelines and pending retirement are excluded. The [summary](evidence/scale/summary.csv) includes observed median host encode and dispatch durations over frames 2–12. Some software processes overlapped. Timings include driver scheduling and backpressure. No speedup, GPU time, residency or FPS inference is supported.

## Reproduce on Linux x86-64

Use the [pinned setup](README.md) and a fresh workspace. To inspect recorded results without rendering, run `./qualify verify evidence/scale`. For a new comparison with the original JavaScript package and adapter logs, run the following.

```sh
./setup
./dev test
(cd reference && npm ci --ignore-scripts)
./qualify run out/new
./qualify verify out/new
./dev boat-compact >out/boat-compact.csv
./dev boat-visibility >out/boat-visibility.csv
./checks/plate visibility out/estimate.png
```

With the official [0.0.27](https://github.com/anomalyco/blood/releases/tag/v0.0.27) and [0.0.28](https://github.com/anomalyco/blood/releases/tag/v0.0.28) distributions extracted into separate folders, set BLOOD27 and BLOOD28 to the absolute directories containing their respective blood executables. The verified 0.0.28 Linux x86-64 archive SHA-256 is `6722f48ec0407017595c0539682077132385607710f1657e3766884a6483365b`.

```sh
PATH="$BLOOD27:$PATH" ./fresh
PATH="$BLOOD28:$PATH" ./fresh
```

Both [0.0.27](evidence/scale/fresh-27.log) and [0.0.28](evidence/scale/fresh-28.log) ran an isolated external package with [explicit FFI and linkage](checks/manifest). The intentionally broken shader tests rollback. Each matched the first default hash and a 17-submission visibility run against frame 16 with no intervening readback. Each rejected simultaneous host and estimated masks, reset to the original first image and closed at zero owned bytes. The high-resolution runner used 0.0.27. Only the separate consumer was qualified on 0.0.28.

**Hardware gate.** On a physical Linux Vulkan host with the desired adapter selected in the process environment, use the system Vulkan loader and run these headless commands. No system settings change is needed.

```sh
unset SDK
./setup
./qualify native out/hardware
grep '^Vulkan ' out/hardware/*.log
./qualify report out/hardware
```

Confirm a physical adapter and record driver versions. Compare against Dawn on that same adapter with `./qualify run out/hardware-pair` after installing the locked reference dependencies. Exact mismatches warrant investigation. Do not require cross-driver bit equality with llvmpipe. Inspect thin edges, recovery and cuts, then use hardware timestamps and allocation telemetry in a separate profiling run with readback disabled. Validate asynchronous errors and device loss before promotion. This describes the earlier checkpoint. For the current Metal host see [the portable checkpoint](PORTABLE.md).

**Earlier optional bgpu adapter checkpoint.** No separate A/B package was available here. A future adapter needs the same wgpu-native ABI, explicit device/queue ownership, native texture access, usage flags and submission ordering without blocking readback. Wait for the existing independent controls before binding it. There is no new dependency or second renderer.

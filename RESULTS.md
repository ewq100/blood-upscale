# Stillwater evidence

**Software Vulkan only.** llvmpipe LLVM 19.1.7, 256 bits, Mesa 25.0.7-2+deb13u1. The Blood consumer uses wgpu-native 0x1d000101. The independent upstream path uses Dawn through Node. See [device and lifetime logs](evidence/runs.log), [the upstream inventory](reference/original.json) and [the Blood rollup](evidence/report.csv).

## Controlled comparison

The original 30-frame run was first repeated with the pinned JavaScript core. Its entire metrics JSON reproduced byte for byte. Intercepting createShaderModule yielded the [six WGSL hashes](reference/shaders.sha256). The native separate-scratch and compact implementations both reproduced all 30 packed frame hashes including the reset. The second clip adds an independently moving boat. On that clip separate and compact matched each other on all 30 frames. The boat is a native extension with no independent Dawn golden.

Every mode renders 643 × 362 into 960 × 540 at a fixed 1/60 second step. Frames 0–11 stand still, 12–23 move the camera 5.75 design units per frame, 24–28 stop, and 29 jumps to a new position with a reset. The boat moves 40.25 world units per moving frame before camera compensation. Water, trees, thin railing and a receding board pattern exercise different frequencies and depths.

The comparison shader computes the reference with four native subpixel samples averaged in linear light. Bilinear uses independent unjittered low-resolution pixel centers in linear light. Each hash covers three consecutive RGBA8 planes in reference, bilinear, temporal order. RGB is clamped and raised to 1/2.2 before packing. The reference alpha carries the display-space reveal mask. Equality here cannot establish equality of unclamped floats or internal history.

**Mean absolute RGB error during motion**, in 8-bit levels. Reveal means the current pixel center reprojects inside the previous image and was covered by geometry more than 0.1 view units nearer. Sums are weighted by pixel count across the 12 pan frames, totaling 79,568 revealed pixels without the boat and 109,001 with it.

| Clip and mode | Whole | Reveal | Elsewhere | Residual change | Worst channel |
|---|---:|---:|---:|---:|---:|
| Pan bilinear | 4.989 | 8.801 | — | — | — |
| Pan original / compact | 4.324 | 14.338 | 4.194 | 4.090 | 209 |
| Pan half hint | 4.208 | 10.010 | 4.133 | 3.974 | 206 |
| Pan full hint | 4.168 | 9.002 | 4.106 | 3.957 | 206 |
| Boat bilinear | 4.970 | 8.352 | — | — | — |
| Boat separate / compact | 4.413 | 14.267 | 4.238 | 4.294 | 209 |
| Boat full hint | 4.194 | 8.628 | 4.115 | 4.098 | 206 |

The full hint reduces reveal error by **37.2% and 39.5%**, respectively. Both retain visible edge errors. The no-boat first stationary frame starts at 4.830 whole-image error and reaches 3.643 by frame 11. All seven variants have cut-frame error 4.647.

Residual change is mean absolute change of the signed RGB error at a fixed screen pixel. It includes motion during pans. During the stationary frames 4–11 this flicker measure is unchanged at 0.437 without the boat and 0.434 with it. During frames 25–28 after stopping, it rises from 0.252 to 0.263 and 0.270 to 0.282 respectively with the full hint. Mean error during recovery (24–28) falls from 4.345 to 4.141 and 4.402 to 4.160. The half-strength trial has lower post-stop flicker than full (0.255 on pan) but leaves substantially more trailing. **Rejected as a preset.** It remains a reproducible experiment. The library defaults to no mask.

The hint is computed at jittered input pixels by querying previous procedural geometry at the motion-compensated location. This includes the analytic scene beyond the viewport. It never samples the native reference or its reveal mask. All variants allocate and evaluate this fixture path to isolate the effect of binding a mask. This is unusually good host visibility information. Real applications must supply their own reliable hint and account for production cost. The standalone mask costs 931,064 input bytes at this size.

## Resource accounting

| Configuration | Owned textures and buffers | Fixture textures and buffers | Total requested bytes |
|---|---:|---:|---:|
| Original Dawn | 30,987,209 | 17,096,952 | 48,084,161 |
| Native plain | 30,054,801 | 18,028,032 | 48,082,833 |
| Native compact | 28,192,673 | 18,028,032 | 46,220,705 |

The original counts all device createBuffer and createTexture calls through setup, including internal allocations hidden from the public allocator. The native bridge counts payload from each created handle, including both sides of every history, plus uniform and scatter buffers. The fixed native path omits the generated mask, a second constants buffer and unused exposure metering storage. Its fixture adds a mask and a larger parameter buffer. The native fixture includes two 6,220,800-byte comparison/readback buffers. Two additional same-size CPU comparison arrays are outside the table. No allocator alignment, driver reservation, bind groups, shader caches, memory residency or peak VRAM is inferred.

**Kept by default.** Compact drops two R32Float allocations, 20 resources down to 18. Dilated depth is written in reconstruction and last read in depth-clip. The current luma destination has the same format and extent. Shading-change fully writes it later in a separate pass, leaving the previous luma untouched. See [bindings](upscale/upscale.blood) and [luma writes](upscale/shaders/shading-change.wgsl#L283-L297). The isolated saving is 2 × 643 × 362 × 4 = **1,862,128 bytes**. This reuse depends on the six-pass schedule. Disable it before adding a later depth consumer or skipping luma writes.

Lifecycle tests change 643 × 362 → 960 × 540 to 642 × 362 → 800 × 450 and back. Replacement overlaps raise live payload to 50,038,486 bytes. Library ownership returns to zero after every close. Invalid settings, wrong dimensions and formats, null input, zero delta, unavailable output and missing file are rejected. [The fresh consumer](evidence/fresh.log) intentionally compiles one invalid shader and verifies that the original submitted output survives. A run with no readback until submission six matches the per-frame result at frame 5. These checks cover logical lifetime. Native in-flight retirement and device loss need hardware tests.

## Host work

Nearest-rank p50/p95 wall durations over frames 4–28, one 25-sample window per mode. Encoding includes input checks, constants, transient views, six bind groups and pass encoding. Dispatch includes encoder finish and queue submission. Readback, fixture rendering, file output and CPU metric loops are outside the timed region. The serialized measurement fixture, software execution and queue backpressure strongly affect timings.

| Pan mode | Encode p50 / p95 ms | Dispatch p50 / p95 ms |
|---|---:|---:|
| Plain | 0.131 / 2.358 | 53.470 / 58.396 |
| Compact | 0.133 / 3.481 | 53.369 / 58.930 |
| Compact + full hint | 0.111 / 2.644 | 50.498 / 55.658 |

These observations support neither a speedup claim nor a hardware FPS estimate. Recompute the table from the committed CSVs with `blood run checks/report.blood --offline -- evidence`. A fresh `./benchmark` checks all seven clips against non-timing fields. The optional illustration reads the hashed boat frame 16, with nearest-neighbor 3× crops of the trailing edge.

## Later visibility qualification

The measurements above cover the original analytical hint and 960 × 540 comparison. See [the distinct input-based test](VISIBILITY.md) for the opt-in estimator, high-resolution upstream comparisons, requested resize peaks and two compiler runs.

# Portable checkpoint and release gates

**Experimental source alpha.** The ordinary six-pass path, its upstream WGSL files, and the earlier measurements remain available. The compact allocator stays on. Both experimental quality switches stay off by default.

## Clean installation

Use a new extraction per architecture. Install dependencies inside the project. Bring Blood 0.0.27 with Clang 19 on glibc Linux x86-64 or use Blood 0.0.28 and Xcode command-line tools for the next macOS trial. No library needs to go in a system directory. The scripts expect curl, unzip and sha256sum or shasum.

| Target | wgpu-native 29.0.1.1 | bgpu-native 0.1.5 |
|---|---|---|
| Linux x86-64 Vulkan, Blood 0.0.27 | Clean package and separate consumer passed on llvmpipe | Same executable and separate consumer passed on llvmpipe |
| macOS arm64 Metal, Blood 0.0.28 | Prior native and scratch timing trials passed. Recheck the packaged build | Prior source build and scratch timing trials passed. Recheck the packaged build |
| macOS Intel | Archive and headers verified only | Unqualified source build |
| Other platforms | No setup or support claim | No setup or support claim |

### Official path

```sh
./setup
blood lint
./dev test
./dev build
BU_PORTABLE=1 ./fresh
./dev lifecycle >out/lifecycle.csv
./qualify extended out/wgpu-wide
./probes out/wgpu-probes >out/wgpu-probes.csv
```

Use plain `./fresh` on the exact Linux reference stack to enforce both stored hashes. BU_PORTABLE=1 keeps rollback, invalid mask, queue, reset, first-image replay and teardown assertions but skips the comparison against llvmpipe hashes. Save the two printed hashes for same-host comparison. The broken shader error during this test is intentional. The original Dawn JavaScript control still requests Vulkan. Use `./qualify extended` for the native three-mode comparison on either OS.

### Optional backend

The Blood package links the same v29 C ABI in both cases. The sample requests Metal on macOS and Vulkan on Linux. No extra renderer, windows or per-driver shaders. The default launch uses the official library. The explicit selector changes the search path only in child processes. The host checks the loaded symbol's library against the selected file using dladdr and filesystem identity. A missing or mismatched path fails the launch. Linux requires a libc with dladdr (tested on modern glibc). Unset BU_BACKEND to switch back.

On Linux run `./setup bgpu`. It verifies the official dependency and the separate upstream bgpu-native release archive and shared object. On macOS use a trusted source checkout of [bgpu-native-v0.1.5](https://github.com/Joseluk/bgpu/tree/320d8dc0f6cac5428bd3a4b7a96ba4095af1cdbd). A reproducible trial recipe follows. Set BGPU_SRC to the absolute clean source directory. The local digest identifies this build only. The project provides no preapproved macOS bgpu binary.

```sh
test "$(git -C "$BGPU_SRC" rev-parse HEAD)" = 320d8dc0f6cac5428bd3a4b7a96ba4095af1cdbd
test -z "$(git -C "$BGPU_SRC" status --porcelain)"
mkdir -p out/local-bgpu
export BGPU_DYLIB="$PWD/out/local-bgpu/libwgpu_native.dylib"
(cd "$BGPU_SRC" && blood build bgpu_native --emit cdylib --release -o "$BGPU_DYLIB")
export BGPU_SHA256="$(shasum -a 256 "$BGPU_DYLIB" | cut -d' ' -f1)"
./setup bgpu
```

Then run the same consumer and native cases with the optional library.

```sh
BU_BACKEND=bgpu BU_PORTABLE=1 ./fresh
BU_BACKEND=bgpu ./qualify extended out/bgpu-wide
BU_BACKEND=bgpu ./probes out/bgpu-probes >out/bgpu-probes.csv
```

Retain logs and compiler versions. Confirm the reported library, adapter, backend, and per-frame metrics. The current [Linux evidence](evidence/native/linux/) includes fresh consumers, 32 device intervals per mode and backend, and matching glass hashes on both libraries. Logs have local paths removed. The prior [scale controls](evidence/scale/) were collected separately.

## Quality decision

`Config { visibility:true, resolve:true, ... }` enables the new path. When a stationary background might have become exposed, require the reprojected occluder to be absent from the current 3×3 depth footprint before rejecting history. The new [display pass](upscale/shaders/resolve.wgsl) gathers four adjacent visibility values and blends at most 80% of a current-frame sample into the display result. The sample uses the jitter offset and a smoothstep remapping of fractional texel position. The output pass keeps the original alpha and does not write to temporal history. The earlier visibility mode still ignores stationary backgrounds. No analytic label is bound to either estimator.

All new image measurements use **software Vulkan**, 67% input per axis and the [previous definitions and trajectory](VISIBILITY.md). The high-resolution controls below come from the stored checkpoint. The new runner also reproduced its full 1080p visibility clip byte for byte. The Blood report checks matching frame numbers, reveal counts, bilinear sums, resource requests and exact startup and cut hashes. All nine whole-image averages below refer to frames 4–9. The rightmost column measures the fraction of the previous gap to bilinear that was eliminated.

| Output | Whole MAE, visibility → resolve | Reveal MAE, visibility → resolve | Bilinear reveal | Gap closed |
|---|---:|---:|---:|---:|
| 1080p | 2.253 → 2.245 | 4.834 → 4.527 | 4.323 | 60% |
| 1440p | 1.802 → 1.797 | 3.663 → 3.416 | 3.267 | 62% |
| 4K | 1.228 → 1.225 | 2.590 → 2.362 | 2.202 | 59% |

Bilinear still wins that subset. Initial and post-stop stationary residuals match visibility. Motion residual change increases from 2.485 to 2.499, 1.963 to 1.972 and 1.386 to 1.390 respectively. Core texture and buffer payload is unchanged at 450,941,237 bytes at 4K with a 651,377,730-byte 1440p-to-4K replacement overlap. See [the raw aggregates](evidence/native/sizes.csv). No VRAM inference.

### Counterexamples and extra probes

The 960 × 540 [probe data](evidence/native/probes.csv) use the same short schedule. Vertical moves the front trees four times as far as the background. Object moves the boat across a stationary view. Glass composites a 38% tinted surface over the opaque scene and uses front-layer motion and depth. It tests one composited layer, leaving independent alpha and multilayer transparency unqualified. The hard cut clears history on frame 13. Object and glass cut images match an independent clean first frame on llvmpipe.

| Probe | Whole MAE, visibility → resolve | Reveal MAE, visibility → resolve | Bilinear reveal |
|---|---:|---:|---:|
| Vertical | 4.742 → 4.748 | 13.570 → 13.181 | 13.462 |
| Object | 3.778 → 3.757 | 11.043 → 8.834 | 7.167 |
| Glass | 4.205 → 4.102 | 6.615 → 3.935 | 3.898 |

Vertical whole error rises 0.006. Vertical post-stop flicker stays at 0.543 against 0.413 on compact. This remains a reason to leave the feature optional. [Rejected trials](evidence/native/trials/) include full unshaped bilinear replacement on the long boat clip, which increased whole error from 4.169 to 4.193. Boosting the blend to min(1,2.5 × response) gave worse 1080p reveal error (4.542 versus 4.527) and residual change (2.514 versus 2.499). The selected blend keeps the 960 × 540 long-clip whole error at 4.164, with reveal error 8.644 versus 9.163 on visibility and 8.352 on bilinear.

Reproduce the report without repeating the software rendering.

```sh
mkdir -p out/review
cp evidence/scale/compact-*.csv evidence/scale/visibility-*.csv evidence/native/resolve-*.csv out/review/
blood run checks/scale.blood --offline -- out/review extended
blood run checks/scale.blood --offline -- evidence/native/probes probes
```

## Device-only timing

[Timestamp diagnostics and compatibility](TIMESTAMP.md) cover the one pre-resolve wait per completed profiling batch. This wait and subsequent mapping can cost host wall time. Both are outside the reported device intervals. Ordinary dispatch remains asynchronous.

```sh
./profile 1920 out/metal-wgpu
BU_BACKEND=bgpu ./profile 1920 out/metal-bgpu
```

Use 960, 1920, 2560 or 3840 for display width. The fixture requests TimestampQuery on a headless device and runs four warm-up frames followed by 32 moving frames per mode. Timestamps bracket the beginning of reconstruction and the end of the final display pass on the queue. They include intervening GPU work and barriers. Scene creation, CPU encoding, presentation and later query resolve are outside that interval. The host maps only the timing buffer once at batch end, with no image readback. Raw tick differences use wgpuQueueGetTimestampPeriod and round to nanoseconds. The 32 intervals add two 512-byte buffers at collection plus opaque query state. Invalid order, missing features or invalid periods fail the run. Check the logs for the actual adapter. There is no CPU fallback.

The supplied Linux intervals validate the code path on llvmpipe only. For physical evidence run three rounds per resolution, alternate backend order, retain raw samples and adapter logs, compare p50/p95 across runs, and repeat image checks separately. Measure residency and device loss independently.

**Prior Mac baseline supplied by the hardware owner.** On an earlier standalone build with local manifest/backend edits, Blood 0.0.28 and Apple M5 Pro Metal, 12 default/visibility runs passed across three sizes and both libraries. Packed hashes differed by backend. Both reported 4K reveal MAE 4.616 → 2.590 against 2.202 bilinear. Host dispatch p50 was 0.084 / 0.096 ms for wgpu and 0.107 / 0.119 ms for bgpu. These are host intervals on the earlier code. See [the follow-up timing measurements](TIMESTAMP.md) for the later Metal scratch build.

## Release checklist

- [x] Keep upstream [pmndrs 0.6.2](notices/upscaler.txt) at eb9324936b0b36e2f69a0bf9568e45be07b1958d, six unchanged hashes, Dennis Smolek and [AMD](notices/FSR2.txt) notices, and separate original extensions. No official FSR parity claim.
- [x] Preserve [wgpu-native MIT](notices/wgpu-native.txt), [WebGPU headers BSD-3](notices/webgpu-headers.txt), [bgpu MIT](notices/bgpu-native.txt), and the locked reference dependencies. SDK binaries stay outside the archive. If redistributing binaries later, include their complete third-party notices and review transitive terms.
- [x] Verify both macOS wgpu ZIP and extracted file hashes, plus Linux clean extraction, build, consumer lifecycle, timing API and probe controls.
- [ ] Run this exact package on physical Linux and Apple Silicon with each selected library, including timing support, fresh consumers and failure cases. Gate Intel macOS separately.
- [ ] Qualify independent alpha, additional motion and scale ratios, HDR, device recovery, asynchronous validation and in-flight memory pressure. Validate compatibility before changing any default.
- [ ] Confirm licence and packaging review before any release.

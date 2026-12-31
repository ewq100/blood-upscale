# blood-upscale

Temporal image reconstruction for a Blood application that already owns a WebGPU device. Render a jittered, lower-resolution image, supply linear depth and unjittered motion, then consume an RGBA16F texture on the same queue. No window, scene graph, camera controller or JavaScript runtime is required by the library.

**Experimental v0.1.0-alpha.1 · Linux Vulkan and macOS Metal · wgpu-native 29.0.1.1 or optional bgpu-native 0.1.5.** The six compute modules come unchanged from [pmndrs/upscaler 0.6.2](https://github.com/pmndrs/upscaler/tree/eb9324936b0b36e2f69a0bf9568e45be07b1958d). This community implementation draws on FSR 2/3. It has no official AMD parity claim. The current scope is temporal upscaling with fixed exposure, no sharpening or frame generation. This alpha has prior neutral Apple M5 Pro Metal and Linux software Vulkan evidence, not application FPS or an exact-package physical qualification. Original Blood API, runtime and diagnostics are included; the community reconstruction modules are not claimed as original.

**Portable alpha.** Read [the install matrix, device timing and release gates](PORTABLE.md) before testing on a different adapter. The optional `visibility:true, resolve:true` configuration narrows the remaining 4K reveal gap by 59% on the software fixture. Both are off by default.

**Visibility refinement.** Set `Config.visibility=true` to estimate newly uncovered areas using the existing inputs and history. No additional texture or buffer is allocated. Our software comparison at 1080p, 1440p and 4K shows 41.8–43.9% less reveal error than the default, with a small post-stop flicker cost. Bilinear still scores better on the reveal subset. Read [the evidence and reproducible commands](VISIBILITY.md).

![Stillwater comparison with a sail moving right, frame 16](evidence/stillwater.png)

With the original analytical hint at 643 × 362 → 960 × 540, reusing scratch reduced library texture and buffer payload **6.20%** while preserving the packed comparison on two 30-frame clips. On the boat clip a host visibility hint reduced mean RGB error on revealed pixels from **14.27 to 8.63** levels. Bilinear still scored **8.35** there. See [the measurements](RESULTS.md) for the flicker cost and scope. This image and these quality comparisons use software Vulkan.

## Run locally

The following quick start targets the Linux reference environment. For macOS see [native setup](PORTABLE.md). Use [Blood 0.0.27](https://github.com/anomalyco/blood/releases/tag/v0.0.27) (#b574eb11, store #b6a0044a), Clang 19, glibc Linux x86-64, Vulkan loader and a compute-capable ICD. Setup uses curl, unzip and sha256sum. It verifies the official wgpu-native archive, both headers, the shared object and all WGSL bytes. It writes only local SDK folders. For offline use set WGPU_DIR to an absolute path containing the pinned include/webgpu and lib trees.

```sh
./setup
blood lint
./dev test                       # Blood VM validation and jitter tests
./dev build                      # repeat explicitly after source changes
./dev boat-full > out/demo.csv   # headless sample and out/boat-full.rgba
./fresh                          # compile a different consumer in a temporary workspace
./benchmark                      # lifecycle, two clips, seven variants, exact software checks
./qualify verify evidence/scale # verify recorded 1080p, 1440p, 4K comparisons
./qualify native                # collect new native host runs, no Node required
./checks/plate                   # optional PNG, needs FFmpeg drawtext and DejaVu Sans
```

Use the system Vulkan driver by default. For the recorded software stack set SDK to a private Mesa /usr directory containing share/vulkan/icd.d/lvp_icd.json, lib/x86_64-linux-gnu and bin. The scripts change only their child environment. The exact hash checks in fresh, benchmark and reference/control target the recorded llvmpipe version. On other adapters inspect the CSVs and any mismatch before accepting results. Run individual modes with ./dev to collect data independently.

**Start integrating** with [the contract](API.md), [the separate consumer](checks/consumer.blood) and [its manifest](checks/manifest). The native package lives entirely under upscale/. Copy the notices and license with it. Blood owns allocation policy, jitter, history, pass bindings, submission order, error handling, sample sequencing, metrics and reporting. C handles the wgpu-native ABI, descriptor chains, reference counts and callbacks. The independent fixture supplies a device, synthetic scene and readback. Shell handles local installation, builds, file comparisons and the optional figure.

## Reproduce the upstream control

The earlier Stillwater reference is included for reproducibility. Its scene, proof, lockfile and original JSON are checked in. Only this upstream control needs Node 24.22.3, Dawn webgpu 0.6.2 and the npm lockfile. The script captures the modules emitted by the published library and compares them without changing the vendored WGSL.

```sh
(cd reference && npm ci --ignore-scripts)
./reference/control
blood run checks/report.blood --offline -- evidence
```

The source pin is eb9324936b0b36e2f69a0bf9568e45be07b1958d. Keep [Dennis Smolek’s MIT and AMD notices](notices/upscaler.txt), [AMD’s license](notices/FSR2.txt) and [dependency credits](notices/) with redistribution. Original contributions are under [MIT](LICENSE). No prebuilt dependencies are bundled.

## Before a stable release

1. Verify the new package on physical hardware, odd sizes, multiple scales, independent alpha and HDR scenes. Compare floating output, in-flight memory and real GPU timestamps at 1440p and 4K.
2. Exercise device loss and asynchronous errors in a real host, review raw-handle ABI and add failure injection under memory pressure. Evaluate a higher-level Blood adapter after a stable native contract.
3. Measure the optional visibility pass on native hardware, and test thin geometry and transparency. Keep the mask optional. Review the dependency notices and release scope before publication.

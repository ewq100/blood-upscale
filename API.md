# Integration contract

Use the workspace member named `upscale`. Declare `Dep { name: "upscale", allow_ffi: true, caps: [.Fs] }` and provide `upscale.Native`. See [the separate consumer manifest](checks/manifest) for explicit Linux and macOS linking when your own C host also uses wgpu-native. The package declares its own bridge, includes and native library. Blood 0.0.27 expects regular files inside a package, including local SDK files. Use the exact same shared library for both sides of the ABI. Set LD_LIBRARY_PATH (DYLD_LIBRARY_PATH on macOS) to the directory containing the verified libwgpu_native.so. Pass a trusted path to the six WGSL files at creation and resize.

## Frame order

The [runnable consumer](checks/consumer.blood) uses the independent fixture's device. A host with its own renderer follows this pattern inside a function with filesystem access that propagates upscale.Error and std.sys.IoError. The host supplies device, renderAndSubmit and consumeAndSubmit.

```blood
provide { upscale.Native } {
    let cfg=upscale.Config {
        input:upscale.Size {w:643,h:362},
        display:upscale.Size {w:960,h:540}
    }
    let ctx=upscale.create(device,cfg,"upscale/shaders")?
    defer { upscale.close(move ctx) }
    for frame in 0..30 {
        if frame==29 { upscale.reset(mut ctx) }
        let j=upscale.jitter(ctx)
        let inputs=renderAndSubmit(frame,j)
        upscale.dispatch(mut ctx,inputs,1.0/60.0)?
        consumeAndSubmit(upscale.output(ctx)?)
    }
}
```

* Use one linear context per independently moving view. Serialize calls per context. Device and texture values are trusted 64-bit native **handles**, never views, arbitrary integers, disposed objects or handles from another device. The API checks null and descriptor fields. It cannot authenticate pointers or establish device ownership. The raw extern service is internal plumbing except for the diagnostics below.
* Input dimensions start at 8 per axis. Display must be between 1× and 3× input on each axis and at most 4096 per axis. Match the aspect ratio apart from rounding. These arithmetic bounds do not guarantee memory availability. Supply positive finite near and far distances, near < far ≤ 1,000,000. Defaults are 1 and 100. The current path assumes perspective, opaque linear color, fixed exposure 1 and a maximum history count of 24.
* `jitter(ctx)` is idempotent until a successful dispatch. Add its offset in **input pixels** to the top-left-origin pixel center when sampling. At the sample scale there are 18 phases. Reset before obtaining jitter on a camera cut. Render all scene inputs at the same jitter. Keep text and UI at native resolution after reconstruction.
* Submit source rendering before dispatch. `dispatch(mut ctx, inputs, dt)?` takes seconds in (0, 1]. It writes constants, encodes all six compute passes and submits on the device queue before returning. Submit work consuming the output before the next dispatch overwrites it. Commands can overlap in flight. Only the measurement fixture waits on readback.
* `output(ctx)?` borrows the persistent display-size RGBA16Float texture with TextureBinding, StorageBinding and CopySrc usage. Do not release or destroy it. Treat it as read-only until the next dispatch, reset, resize or close. Handle transfer functions and compositing in the host.
* `reset(mut ctx)` invalidates output, restarts jitter and flags the next frame for history rejection. It preserves the submission counter. `resize(mut ctx,newConfig,shaderDir)?` builds replacement pipelines and resources first, so transient payload includes both sets. Success starts a new generation at frame zero. A synchronous creation error leaves the old context usable. Consume the linear context exactly once with close, including on error paths.

## Inputs

Use explicit 2D, single-layer, single-mip, single-sample WGPUTexture objects at input size, all with TextureBinding usage. The pinned native implementation can report an unspecified dimension if the descriptor left it implicit. Keep inputs alive through submission. No CPU upload or readback is required by the library.

| Inputs field | Format | Meaning |
|---|---|---|
| color | RGBA16Float | Linear scene RGB with opaque alpha |
| depth | R32Float | Positive linear view distance, smaller is nearer |
| velocity | RGBA16Float | XY current minus previous, excluding projection jitter |
| reactive | RGBA8Unorm or zero handle | Red 0 preserves normal history, 1 strongly favors this frame |

The default motion_x and motion_y of 0.5 and −0.5 convert NDC XY differences to top-left UV differences. For UV differences use 1 and 1. For right/down **input pixel** differences use 1/input.w and 1/input.h. Both scale components must be finite in [−16,16]. Validate finite source pixels and the correct sign in the host. The sample writes twice the analytical horizontal displacement divided by 960, without adding the jitter difference. Temporal masks come from host geometry and are optional.

## Diagnostics and failures

`diagnostics(ctx)` returns bytes and resources for owned textures and buffers, submission frame, jitter phases, generation and the last successful CPU encode_ns. `upscale.Native.live()` and `upscale.Native.peak()` track process-wide logical payload from this linked library. A release drops the counter even if queued work still retains a backing allocation. These diagnostics exclude views, bind groups, samplers, pipelines, driver alignment and CPU state.

Bounds, InvalidDevice (also ABI mismatch), Shader, Allocation, Input, Submit and NoFrame identify synchronous failures. Filesystem errors propagate separately. Setup uses native validation scopes. Dispatch avoids a blocking error-scope poll. Submit success means commands were handed to the queue. Install device loss and uncaptured error callbacks in the host, discard the context on asynchronous failures, and recreate it on a recovered device. Device loss, out-of-memory behavior and callback threading require separate qualification. The fixture assumes the pinned synchronous native adapter/device requests and aborts on unexpected device errors.

## Optional input-based visibility

Set `visibility:true` in Config at creation or resize. This adds a seventh compute pass and loads visibility.wgsl. Keep Inputs.reactive at zero. Providing both signals returns Error.Input before any pass is encoded. Existing configs default to the original six passes. The estimate uses the same fixed exposure and motion scale as the main path. It requires no new host resources. Any changes to the history encoding, pass order or depth convention must revisit [the estimator and its limits](VISIBILITY.md). Disable it for scenes with unreliable depth or motion. A reset masks out the estimate for that frame.

## Optional reveal resolve

Use `visibility:true, resolve:true` in Config to run the stationary-background check and the selective output filter. Resolve without visibility raises Bounds. The estimator uses a private high flag (0x40000000) unused by the pinned upstream code. The final pass uses resolve.wgsl in place of blit.wgsl. Both shaders remain packaged. The filter updates display color alone. The stationary-background check can also change accumulation. Keep the default for applications requiring the original output. See [the portable checkpoint](PORTABLE.md) for limits.

## Device timing

Create a device with WGPUFeatureName_TimestampQuery enabled. For a dedicated profiling interval call `upscale.begin_profile(mut ctx,count)?`, dispatch exactly count frames (1–512), then call `upscale.end_profile(mut ctx,mut times.view_of_mut())?` with a Vec of exactly count u64 entries. At batch end, collection waits for submitted device work before resolving the queries, then waits for the readback map. The pre-resolve drain can include unrelated work on a shared device. It adds no per-frame wait. See [timestamp compatibility](TIMESTAMP.md). Values are elapsed device nanoseconds, rounded to integers. The calls return Error.Timing for unsupported or invalid requests. Do not resize, overlap intervals or move the context to a different thread within a capture. Close discards pending queries. The ordinary dispatch path has no readback. Two temporary resolve and mapping buffers add 32 bytes per frame to the library's logical peak at collection. Opaque query storage is outside this byte counter.

Both native backends use the same ABI and caller-owned device contract. Do not mix handles from two library instances. Link exactly one. The sample launcher checks the loaded library's device and inode against its explicit choice. On Apple platforms the manifest selects macos and the fixture requests Metal. On Linux it requests Vulkan.

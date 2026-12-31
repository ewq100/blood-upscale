struct FsrConstants {
    renderSize      : vec2f,  // offset  0 — jittered render resolution (px)
    displaySize     : vec2f,  // offset  8 — output resolution (px)
    renderSizeInv   : vec2f,  // offset 16
    displaySizeInv  : vec2f,  // offset 24
    jitter          : vec2f,  // offset 32 — current sub-pixel offset (render px, top-left origin)
    jitterPrev      : vec2f,  // offset 40
    motionScale     : vec2f,  // offset 48 — NDC velocity delta -> UV delta (0.5, -0.5)
    depthNearFar    : vec2f,  // offset 56 — camera near/far for linearization
    sharpness       : f32,    // offset 64 — RCAS attenuation 0..1 (1 = sharpest)
    maxAccumulation : f32,    // offset 68 — max history sample count
    exposure        : f32,    // offset 72 — pre-exposure before invertible tonemap
    deltaTime       : f32,    // offset 76 — seconds
    flags           : u32,    // offset 80 — FLAG_* bits
    frameIndex      : u32,    // offset 84
    debugMode       : u32,    // offset 88 — DebugView
    exposureTaps    : u32,    // offset 92 — fixed metering grid, uniform loop bound
}
@group(0) @binding(0) var<uniform> C : FsrConstants;

const FLAG_RESET : u32 = 1u;
const FLAG_REVERSED_DEPTH : u32 = 2u;
const FLAG_PERSPECTIVE : u32 = 4u;
const FLAG_INPUT_REINHARD : u32 = 8u;
const FLAG_INPUT_DISPLAY : u32 = 16u;
const FLAG_LOCKS : u32 = 32u;
const FLAG_AUTO_EXPOSURE : u32 = 64u;
const FLAG_SHADING_CHANGE : u32 = 128u;
const FLAG_REACTIVE : u32 = 256u;
const FLAG_RCAS_DENOISE : u32 = 512u;
const FLAG_EXTERNAL_EXPOSURE : u32 = 1024u;

fn hasFlag(bit : u32) -> bool { return (C.flags & bit) != 0u; }

fn luma(c : vec3f) -> f32 {
    return dot(c, vec3f(0.2126, 0.7152, 0.0722));
}

fn rgbToYCoCg(c : vec3f) -> vec3f {
    return vec3f(
         0.25 * c.r + 0.5 * c.g + 0.25 * c.b,
         0.5  * c.r             - 0.5  * c.b,
        -0.25 * c.r + 0.5 * c.g - 0.25 * c.b,
    );
}

fn yCoCgToRgb(c : vec3f) -> vec3f {
    return vec3f(
        c.x + c.y - c.z,
        c.x       + c.z,
        c.x - c.y - c.z,
    );
}

@group(0) @binding(1) var inputColor : texture_2d<f32>;
@group(0) @binding(2) var linearSampler : sampler;
@group(0) @binding(3) var prevExposure : texture_2d<f32>;
@group(0) @binding(4) var exposureOut : texture_storage_2d<rgba16float, write>;
@group(0) @binding(5) var externalExposure : texture_2d<f32>;
@group(0) @binding(6) var hostPreExposure : texture_2d<f32>;
@group(0) @binding(7) var resetSignal : texture_2d<f32>;

// 32×32 = 1024 bilinear taps across the whole frame — a coarse but stable
// average for exposure (each tap already averages 4 texels).
const EXPOSURE_TAPS : u32 = 32u;
// Middle-grey target: the exposure maps average scene luma to this.
const EXPOSURE_KEY : f32 = 0.18;
// Clamp so a pitch-black or fully blown-out frame can't drive exposure to
// infinity/zero and destabilize the accumulation it is meant to steady.
const EXPOSURE_MIN : f32 = 0.02;
// The brightening cap is also the dark-scene highlight ceiling. History is
// stored in f16 as x/(1+x), x the pre-exposed color, and tonemapInvert clamps
// at 0.999: nothing resolves above 999 / exposure, and below that a stored
// value moves in relative steps of ~(1 + x)/2048. A mostly-black frame drives the
// log-average to its floor, so the old cap (80) put every highlight above
// ~12.5 linear on the ceiling and averaged sub-pixel ones to the same value
// whatever their brightness (issue #49). 8 (three stops) lifts the ceiling to
// ~125 and stays above every bench scene's metered target (2.4–6.8), so
// ordinary scenes are unchanged. Highlights can't key the exposure instead:
// the 32×32 taps miss small and sub-pixel lights. See bench/docs/NEXT-STEPS.md.
const EXPOSURE_MAX : f32 = 8.0;
// Eye-adaptation rate (per second) toward the target exposure.
const ADAPT_SPEED : f32 = 2.5;
// Adaptation dead-band, in stops. The metering taps read the JITTERED input, so
// on a still scene the log-average wobbles with the jitter phase (edges and
// sub-pixel detail land on different texels each phase). Easing toward that
// moving target re-conditions the stored history every frame (plus f16 storage
// rounding of the exposure itself), which reads as low-level contour shimmer
// across smooth gradients. Holding the stored exposure exactly while the target
// stays within 1/16 stop (~4.4%) freezes a still scene's conditioning
// bit-for-bit; genuine lighting changes are far larger and adapt as before.
// Exposure is divided back out before display, so resting up to 1/16 stop off
// target changes nothing visible.
const ADAPT_DEADBAND_STOPS : f32 = 0.0625;

// Lanes per axis of the 8×8 workgroup that shares the metering grid.
const EXPOSURE_LANES : u32 = 8u;
// One partial log-sum per lane; the tree below folds them into slot 0.
var<workgroup> laneLogSums : array<f32, 64>;

// Provided exposure (issue #98): with auto-exposure off or an app-supplied
// exposure, the epilogue would override the metered value, so nothing is
// metered. Publishes the epilogue's .r, .b and .a exactly; .g, the metered
// average luma that no shader reads, is 0 for "not metered".
fn publishProvidedExposure() {
    let hostRaw = textureLoad(hostPreExposure, vec2i(0), 0).r;
    let host = select(1.0, hostRaw, hostRaw > 0.0);
    let reset = hasFlag(FLAG_RESET) || textureLoad(resetSignal, vec2i(0), 0).r > 0.5;
    let ext = textureLoad(externalExposure, vec2i(0), 0).r;
    let exposure = select(C.exposure, ext, hasFlag(FLAG_EXTERNAL_EXPOSURE));
    textureStore(exposureOut, vec2i(0), vec4f(exposure, 0.0, host, select(0.0, 1.0, reset)));
}

@compute @workgroup_size(8, 8)
fn main(
    @builtin(global_invocation_id) gid : vec3u,
    @builtin(local_invocation_index) lane : u32,
) {
    // The flags are uniform, so this return leaves the barriers below in
    // uniform control flow. UpscalerCore dispatches this form, not the
    // every-texel reduction, whenever the metering is unused.
    if (!hasFlag(FLAG_AUTO_EXPOSURE) || hasFlag(FLAG_EXTERNAL_EXPOSURE)) {
        if (lane == 0u) { publishProvidedExposure(); }
        return;
    }

    // Geometric mean of luminance (average in log space) resists a few bright
    // pixels dragging the whole exposure, matching FSR2's log-average.
    // The 64 lanes split the 32×32 grid: lane (x, y) takes rows y, y + 8, …
    // and in each row columns x, x + 8, x + 16, x + 24, so 16 taps a lane with
    // the serial form's UVs and per-tap math. Only the summation order differs
    // (16-tap lane sums, then a 64-way tree). The row loop keeps the uniform
    // bound that holds DXC's compile time down (docs/windows-followups.md); the
    // column loop is 4 constant steps. gid is the local id: one workgroup runs.
    var logSum = 0.0;
    for (var y = gid.y; y < C.exposureTaps; y = y + EXPOSURE_LANES) {
        for (var i = 0u; i < EXPOSURE_TAPS / EXPOSURE_LANES; i = i + 1u) {
            let x = gid.x + i * EXPOSURE_LANES;
            let uv = (vec2f(f32(x), f32(y)) + 0.5) / f32(EXPOSURE_TAPS);
            let c = textureSampleLevel(inputColor, linearSampler, uv, 0.0).rgb;
            logSum = logSum + log2(max(luma(c), 1.0e-4));
        }
    }
    laneLogSums[lane] = logSum;
    workgroupBarrier();
    for (var stride = 32u; stride > 0u; stride = stride >> 1u) {
        if (lane < stride) {
            laneLogSums[lane] = laneLogSums[lane] + laneLogSums[lane + stride];
        }
        workgroupBarrier();
    }

    // Both returns come after the last barrier, which every lane must reach.
    if (any(vec2f(gid.xy) >= C.displaySize)) { return; }
    if (lane != 0u) { return; }
    logSum = laneLogSums[0];

    // Meter host-invariantly (FSR2 divides pre-exposure out of every input
    // load): the app already metered what it baked in, so a host pre-exposure
    // step must not send auto-exposure re-adapting — that multi-frame
    // conditioning drift would desynchronize history from the current frame
    // and read as a full-screen shading change.
    let hostRaw = textureLoad(hostPreExposure, vec2i(0), 0).r;
    let host = select(1.0, hostRaw, hostRaw > 0.0);
    let avgLum = exp2(logSum / f32(EXPOSURE_TAPS * EXPOSURE_TAPS)) / host;

    let targetExposure = clamp(EXPOSURE_KEY / max(avgLum, 1.0e-4), EXPOSURE_MIN, EXPOSURE_MAX);

    // This frame's resolved reset: the CPU flag or the app's GPU signal.
    let reset = hasFlag(FLAG_RESET) || textureLoad(resetSignal, vec2i(0), 0).r > 0.5;

    // Ease toward the target for eye-adaptation; snap on reset so a stale value
    // doesn't slowly fade in after a camera cut / resize.
    let prev = textureLoad(prevExposure, vec2i(0), 0).r;
    var exposure = targetExposure;
    if (!reset && prev > 0.0) {
        exposure = prev;
        if (abs(log2(targetExposure / prev)) > ADAPT_DEADBAND_STOPS) {
            let rate = clamp(1.0 - exp2(-C.deltaTime * ADAPT_SPEED), 0.0, 1.0);
            exposure = prev + (targetExposure - prev) * rate;
        }
    }

    // Manual override: when auto-exposure is off, publish the fixed setting so
    // downstream passes read exposure from one place regardless of mode.
    exposure = select(C.exposure, exposure, hasFlag(FLAG_AUTO_EXPOSURE));

    // App-supplied exposure wins over both: a pipeline that already computes
    // exposure (its own metering pass) feeds it here, and every downstream
    // pass keeps reading this one 1×1 value. That includes the shading-change
    // detector, which scales both frames by this conditioning exposure (.r).
    // avgLum (.g) stays our own measurement, but no shader reads it.
    let ext = textureLoad(externalExposure, vec2i(0), 0).r;
    exposure = select(exposure, ext, hasFlag(FLAG_EXTERNAL_EXPOSURE));

    // Host pre-exposure rides along in .b: 0 (the dummy) means "not supplied"
    // and publishes as 1.0 so the accumulate-side ratio correction is inert.
    // .a is the resolved reset, read by shading change and accumulate.
    textureStore(exposureOut, vec2i(0), vec4f(exposure, avgLum, host, select(0.0, 1.0, reset)));
}

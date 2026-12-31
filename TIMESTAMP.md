# Timestamp collection and diagnostics

This complete source package includes the diagnostic probe from the preceding standalone checkpoint. No overlay is needed.

## Compatibility change

After validating the active capture and exact sample count, `bu_collect` calls `wgpuDevicePoll(s->d,true,NULL)` once before encoding the query resolve. This drains previously submitted device work, potentially including other users of the same device. The existing wait for the readback map follows the resolve. Both waits happen after the measured passes. Use a dedicated profiling batch when wall time matters. Ordinary dispatch and the nonprofiling sample have no added wait. Invalid samples still fail the batch.

On Apple M5 Pro Metal the hardware owner observed zero endpoints on the last pair with wgpu-native 29.0.1.1 in the original diagnostic build. Paired passes had two zero endpoints and split passes had a zero end for both single and 32-submission probes. Compact sample 31 had a zero end. bgpu-native 0.1.5 passed. Adding the single pre-resolve drain to a scratch copy made all four probes and the 1080p compact sample pass on each library. This is an observed compatibility workaround. The cause is unresolved.

## Physical repeat on the scratch build

The hardware owner verified 18/18 profiles on that modified diagnostic copy, with two libraries, three sizes and three rounds. Each profile covered three modes with 32 intervals each. Resolve mode median of three per-run device p50 values in ms follows.

| Output | wgpu-native | bgpu-native |
|---|---:|---:|
| 1920 × 1080 | 1.341 | 1.360 |
| 2560 × 1440 | 2.364 | 2.389 |
| 3840 × 2160 | 5.235 | 5.283 |

These timings do not establish a general backend advantage or application frame rate. Raw physical scratch-build logs are not included. The exact packaged archive still needs a native repeat.

## Packaged source on Linux

[Linux logs and CSVs](evidence/drain/) use Blood 0.0.27 and Vulkan llvmpipe, Mesa 25.0.7, for correctness only. Each library passed all 66 minimal intervals and 32 compact device intervals at 960 × 540. Adapter and period are logged. Local library directories are omitted. [Earlier probe logs](evidence/clock/) precede the workaround.

The 30 unprofiled `./dev boat-compact` frames per loader match an earlier portable archive, including SHA-256 of the packed images, error metrics and requested bytes. Only host and encode durations are excluded from the comparison. To reproduce the check from the package root, run the following in Bash.

```bash
set -e
for b in wgpu bgpu; do
  cmp <(cut -d, -f1-5,7-15,17 "evidence/drain/base-$b.csv") \
      <(cut -d, -f1-5,7-15,17 "evidence/drain/$b.csv")
done
```

## Mac, headless

Run each probe independently so a failure on one backend cannot hide the other. The first probe uses the pinned official library. For bgpu, prepare the previously verified 0.1.5 build as in PORTABLE.md. If already installed locally, skip setup for that backend.

```sh
./setup
mkdir -p out
./timestamp-probe >out/wgpu-probe.log 2>&1
echo "wgpu status $?"
BGPU_DYLIB="$BGPU_DYLIB" BGPU_SHA256="$BGPU_SHA256" ./setup bgpu
BU_BACKEND=bgpu ./timestamp-probe >out/bgpu-probe.log 2>&1
echo "bgpu status $?"
```

To capture the full Blood path once, use the previously failing width instead of 1920 if different.

```sh
./dev build
BU_PROFILE=1 BU_TRACE_TIMESTAMPS=1 ./dev boat-compact 1920 >out/compact.csv 2>out/compact.log
echo "compact status $?"
```

Return the exit statuses and stderr logs, including the adapter, library, feature flags, period and raw sample pairs. The diagnostic path has no CPU fallback. Passing one case never converts a failed case into success.

## Interpretation

The C-ABI probe shares device setup, timestamp encoding and collection with the package. Its only shader transforms 65,536 buffer elements. It does not run scene or reconstruction shaders. The same-pass test records both timestamps on one compute pass. The split test records the start of the first and end of the second pass in one command buffer, like the full pipeline. Both tests run with one submission and with 32 submissions sharing a query set, followed by one resolve. Work amounts differ, so compare validity rather than speed.

- Status 1 indicates a CPU validator self-test failure. Run `./timestamp-probe check` for those tests alone.
- Status 2 indicates setup failure, 3 a feature or begin problem, 4 a dispatch problem and 5 a collection or interval problem. Loader, compiler or uncaptured WebGPU failures can also terminate the tool. Read the last logged stage.
- A split-only failure narrows the next check to pass boundaries. A batch-only failure narrows it to reuse across submissions and delayed collection. A passing minimal probe with a failing full dispatch warrants comparing the full trace. None of these observations alone identifies a defective component.
- A valid interval requires a finite positive period within the existing sanity limit, nonzero nonsentinel endpoints and an increasing tick pair. Zero start is conservatively unqualified, even if a backend's clock could genuinely start at zero. The existing range check accepts 1 ns to below 10¹⁵ ns. An invalid pair fails the entire capture without writing partial output. The probe prints every raw pair. The full host prints failed pairs by default and all pairs with BU_TRACE_TIMESTAMPS set.

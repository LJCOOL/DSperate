# DS profiling

DS profiling runs only when the Argon process starts a game with the exact
value `ARGON_PERF_LOG=1`. `DS_PROFILE` alone does not enable it. An unset flag,
`0`, an empty value, or any other value leaves DS profiling disabled. The flag
is resolved once per loaded game.

Enable it in the environment of your usual Argon launch command, for example:

```sh
export ARGON_PERF_LOG=1
# Start Argon through your normal launcher, then load a DS game.
```

Play the scene you want to measure, then exit the game normally to flush the
report. On the Flip, reports go through the core log callback into
`/mnt/SDCARD/.logs/argon.log`. If a frontend provides no log callback, they go
to stderr. A failure to create the temporary report file also falls back to
stderr. No per-frame file writes are added by DS profiling.

Look for these lines:

- `ds_profile: enabled by ARGON_PERF_LOG=1` confirms activation.
- `ds_profile: frames=...` gives the completed core frame count.
- `[profile]` gives CPU, renderer, audio, scheduler and JIT translation stage
  totals in milliseconds, along with probe-cost correction.
- `[frames]` compares typical and slow frames and lists the worst six frames.
- `ds_profile_jit:` gives ARM9 and ARM7 JIT entry counts for this game.

Counters and per-frame history reset between games. Failed loads do not start
profiling. An NDS replacement after a failed state load pauses collection while
the replacement is initialized, then continues the same game report. Duplicate
unload/deinit calls do not emit duplicate reports.

Collection uses DSperate's light profiling level. Heavy per-access counters
remain disabled even if `DS_PROFILE=2` is set. `DS_PROFILE_THREADS=1` optionally
adds a worker-by-worker stage breakdown, but still requires
`ARGON_PERF_LOG=1` to collect data.

The profiler reads thread-local accumulators, so profiling joins 2D and 3D
rendering work before each frame snapshot. This can change overlap and frame
pacing. Use these reports to locate expensive stages, then confirm any proposed
optimization with profiling disabled. The frame breakdown measures core
execution and these joins; it excludes Argon's composition, audio delivery and
presentation work. Existing runner performance logs cover frontend costs.

Renderer worker times overlap emulation time. Rows marked `of which` are nested
measurements and must not be added to their parent totals. JIT translation is
nested inside CPU execution. The stage sum is not an end-to-end frame time.

Collect short scenes; the per-frame history grows with session duration.
For comparisons, use the same ROM, state, input sequence, workers, compiler and
CPU settings. Repeat the same scene at least three times and keep the raw logs.
This setup does not add a fixed warm-up/measurement window or automatically
capture device temperature and frequency. No Flip measurements are bundled.

Unset `ARGON_PERF_LOG` and restart Argon to turn performance logging off.

Core-aware frame skipping is enabled for normal DS play. Argon publishes its
video-suppression intent, and the adapter requests rendering skips one frame
ahead in complete display-period blocks. CPU execution and audio continue.
The core refuses skips that use display capture or the display FIFO; capture
skipping remains disabled. Skipped output is never composed or presented.
Settings and exit screenshots allow up to six frames to recover a complete
picture. Fixed-frame benchmark mode always requests video.

With `ARGON_PERF_LOG=1`, `ds_skip:` reports requested and accepted core skips,
refusals, and withheld recovery frames. These counters reset on load and state
restoration. A skip request affects the following frame, so accepted core
skips and runner presentation skips need not have identical counts.

The raster edge-refresh patch consolidates cached edge-state updates after both
polygon sides have been prepared. Scanline segment changes refresh that cache
once, including the ARMv7 NEON precomputation path. It preserves anti-aliasing,
fill rules, interpolation and worker defaults. Reference framebuffer tests run
with zero through three raster workers; device speedups remain unmeasured.

The default worker configuration is one 3D raster worker and one 2D worker,
selected from the Mario Kart DS device trials. `DS_R3D_THREADS` and
`DS_2D_THREAD` still override these defaults. Unset those variables to test
compiled defaults; `ds_jit:` should show `r3d_threads=1 override=no` and
`2d_thread=1 override=no`. Other games have not been established as optimal
with this configuration.

## ThinLTO and LLVM PGO experiments

The normal build remains unchanged. Enable the optional DS compiler modes with:

```sh
zig build cores -Dds-thinlto=true
zig build cores -Dds-thinlto=true -Dds-pgo=generate -Dds-profile-runtime=/absolute/path/profile-arm.a
zig build cores -Dds-thinlto=true -Dds-pgo=use -Dds-profile=/absolute/path/ds.profdata
```

These flags affect DSperate only. Worker defaults remain 3D=1 and 2D=1.
The standalone Makefile accepts `DSPERATE_LTO=1`, `DSPERATE_PGO=generate`
or `use`, and `DSPERATE_PROFILE=/absolute/path/ds.profdata`. Use `AR='zig ar'`
for ThinLTO archives. Configuration changes invalidate production objects.

Zig 0.16 emits LLVM profile counters but does not automatically link the
profile writer. Training builds therefore require an explicit ARM archive and
fail if it is omitted. Build that archive from compiler-rt matching the LLVM
version shown by `zig cc --version`:

```sh
# Tested with Homebrew Zig 0.16 / Clang 21.1.8.
curl -L --fail https://github.com/llvm/llvm-project/releases/download/llvmorg-21.1.8/compiler-rt-21.1.8.src.tar.xz -o compiler-rt.tar.xz
tar -xf compiler-rt.tar.xz
sh tools/build-ds-profile-runtime.sh compiler-rt-21.1.8.src /absolute/path/profile-arm.a
```

The tested source archive SHA-256 is
`dd54ae21aee1780fac59445b51ebff601ad016b31ac3a7de3b21126fd3ccb229`.
The standalone Makefile uses `DSPERATE_PROFILE_RUNTIME` for this archive.
The runtime is linked into the training core; no extra runtime installation on
the device is required. Device-side profile writing still needs verification.

Install the training core from `zig-out/cores/DS/dsperate_libretro.so` using
our usual release packaging. Before starting Argon on the device, export:

```sh
export LLVM_PROFILE_FILE=/mnt/SDCARD/.logs/ds-training-%p.profraw
```

Leave `ARGON_PERF_LOG` unset during PGO training. Play representative races,
menus and other DS games, then exit Argon normally so LLVM writes the profile.
The instrumented build can run slower and is only for training. Verify that
nonempty `.profraw` files appeared; don't assume quitting a game alone flushes
the profile while Argon remains running. Copy those files back to the host and
merge them with an LLVM tool matching the Zig compiler's LLVM major version.
For the tested compiler, use LLVM 21 `llvm-profdata`; the installed Apple LLVM
17 tool rejected the native smoke-test profile:

```sh
llvm-profdata merge -o /absolute/path/ds.profdata /path/to/training/*.profraw
```

Upstream GCC `.gcda` profiles cannot train this LLVM build. Keep the source
revision, compiler version and compilation settings fixed between training and
profile use. Profile mismatches fail compilation. LLVM PGO profiles compiled
native code, not guest instructions generated by the JIT.

Benchmark normal, ThinLTO, then ThinLTO+PGO builds over the same race section,
with the same worker settings and clock policy. Use production builds with
profiling disabled for the final comparison. Build success does not establish
a speedup, and a Mario Kart-only profile may hurt other games.

## Raster substage timings

With `ARGON_PERF_LOG=1`, the existing `3d spans` stage now has these
`(of which)` rows:

- `3d edges`: polygon edge walks and scanline precomputation.
- `3d depth+attrs`: depth-candidate testing, depth/attribute interpolation,
  and staging span jobs. This includes rejected spans.
- `3d texture`: NEON batch texture gathering and texel padding.
- `3d shading`: NEON batch colour/alpha shading, including toon/highlight work.
- `3d resolve`: the vector batch resolve, including final depth/colour writes,
  blending and edge coverage.
- `3d scalar`: the combined fallback resolve; its texture sampling, shading and
  blending remain together to avoid per-pixel probes.
- `3d shadow`: shadow-mask scanline work.

The vector texture/shading/resolve rows require the ARM NEON build; the scalar
host tests exercise the fallback rows. Timers run once per batch, polygon
precompute call, or staged/shadow scanline, never per pixel. Profiling adds
work, so compare final performance with `ARGON_PERF_LOG` unset.

These rows subdivide `3d spans` and are excluded from overall, per-thread and
frame worker totals. Their calibrated probe overhead is also removed from the
parent span stage. The whole-session table includes all workers; the frame
breakdown's stage rows cover the emulation thread and its stolen raster work.
Consequently, a small per-frame texture row does not mean the band worker did
little texture work. The separate `band workers` row provides aggregate worker
context, not additional wall time. Some span time remains outside these rows,
including chunk bookkeeping and line clears.

## Optional 1500-1800 MHz Mini Flip experiment

Export this before starting Argon, then launch a DS game:

```sh
export ARGON_DS_CPU_MHZ=1800
```

Integer values from `1500` through `1800` inclusive, the `dsperate` core, and
the ARM SigmaStar Mini Flip build enable the experiment. No setting means the
existing ondemand policy. Other values are ignored with a warning. No system
setting or firmware file is modified persistently. Restart Argon with the
variable unset to disable it.

The runner captures the PLL clock and governor, establishes a supported 1200 MHz
userspace baseline, then programs the CPU PLL using the method in
[DraStic's Miyoo SDL port](https://github.com/tigerhu67/nds_drastic/blob/master/sdl2/src/video/mmiyoo/SDL_video_mmiyoo.c).
It requires writable cpufreq controls and `/dev/mem`. Failures trigger rollback
and the normal clock policy. PLL polling has a finite timeout.

Successful startup logs the requested rate and PLL readback. The readback is
calculated from PLL registers; cpufreq may continue reporting its nominal
1200 MHz baseline. Normal session teardown restores the captured clock and
governor and logs the result. Process kills, power loss and hardware lockups
cannot run teardown; reboot before retrying after such a failure.

The ARM build and simulated-register tests can validate the implementation but
cannot establish stability or a speedup on the Mini Flip. Compare the same race
section with 3D=1 and 2D=1, first at the normal clock, then at 1500 MHz, and
then at 1800 MHz. Stop the experiment if it produces crashes, display
corruption or excessive heat.

The `3d depth+attrs` row now has four nested timing rows:

- `3d depth generate`: staging pixel depths, including perspective factors when W-buffer depth needs them.
- `3d depth test`: producing the visibility mask against the top and eligible lower framebuffer layers.
- `3d perspective factor`: generating perspective factors, nested within depth generation, fused depth work, or attribute interpolation.
- `3d attributes`: staging colour and texture coordinates after visibility testing.

These are all `of which` rows. Do not add them to `3d depth+attrs`, to the span total, or to one another: perspective-factor time is already included in its enclosing row. Probe-cost correction also applies to the enclosing rows.

Light profiling reports `3d factor pixels`, `3d factor hidden pixels`, and `3d factor fallback spans` when nonzero. Pixel counts exclude rounded SIMD tail lanes. Hidden pixels are pixels with a zero visibility mask for which factors were generated, including fully rejected spans when depth needed those factors. Fallback spans count all NEON factor calls that repeat their work using exact division, including shadow-mask calls. The four new timing splits and factor-pixel counts describe the normal staged-span path; shadow-mask work remains in `3d shadow`. Counting hidden pixels adds a profiling-only mask scan; it does not change rendering and its work is included in the surrounding timing.

On ARMv7 NEON, all normal spans now generate depths and test visibility in one loop. Varying W-buffer depths first generate the perspective-factor plane, then interpolate depth and test visibility in the fused loop. Attributes reuse the same factors. The generated depth vector feeds the test directly and is also stored for later resolve. Shadow polygons retain the separate kernels. The combined work appears as `3d depth fused (of which)` inside `3d depth+attrs`; separate generation/test rows now describe the remaining shadow paths. Perspective-factor time also nests inside the fused row when W-buffer depths vary. Arithmetic, visibility masks, lower-layer rules and SIMD tail padding are preserved.

## Native DS presentation

With MI_GFX available and display effects off, DSperate hands Argon the two native 256×192 screens through a synchronous private environment command. Argon copies them into staging, then MI_GFX scales them into the existing large-top/small-bottom layout. This avoids composing a 512×384 image in the core and CPU-scaling it again in Argon. Input coordinates and the standard libretro geometry remain unchanged.

The active path logs `video: DS native presentation active`. Screenshots, benchmark hashes, fast-forward badges, effects, unavailable hardware, and unsupported modes use the legacy callback. Retained save-state frames use compact native storage and reconstruct the legacy image when read. Hardware scaling and layout still need visual and performance checks on the device.

## Opaque resolve fast path

With AA off, a complete four- or eight-pixel opaque group whose depth-pass bytes are all 1 writes depth, color and polygon attributes directly. It avoids destination reads and masked merges. Partial groups, failed depth lanes, translucent polygons and AA use the existing path. Native NEON raster tests compare the existing golden pixel hashes with profiling on and off and with 0–3 rendering workers. Device frame-time improvements remain unmeasured.

## Native presentation resource lifetime

Native DS presentation releases its staging lease after the final MI_GFX fence, before the page flip. The worker clears completion callbacks in its own job copy after releasing resources so it cannot release a newly reused lease. Failed or discarded jobs still release through the normal completion path. Each frame plan validates all staging surfaces and flushes their combined prefix once. A full-display native primary needs no clear; letterboxed layouts retain the full-page clear.

## Batched MI_GFX frame plans

Frame plans flush every source before submitting any operation, then submit blits in append order and wait once for the final returned fence. A later submission failure waits for the last accepted fence before reporting the error, preserving source ownership while accepted GPU work finishes. Fence 0 is valid after the 16-bit counter wraps. This applies to the shared runner MI_GFX path. Device testing must confirm top/bottom and overlay ordering and compare presentation time.

SigmaStar documents `MI_GFX_WaitAllDone` as waiting for all tasks or until a specified target fence is reached: https://git.sigmastar.com.cn/html/sgs_docs/D3/NLSSV01C12/platform/MI/gfx.html

## Source ownership wait and recovery policy

The shared MI_GFX source pool now waits on a condition variable when leased, instead of spinning until the display worker finishes. A short mutex guards the lease flag; the producer releases that mutex before using the buffers, allowing the display thread to release source ownership after its fence. Teardown uses the same gate and still drains the worker before freeing buffers. This applies to native DS and generic MI_GFX presentation. Fence and page ownership rules are unchanged.

A failed DS state load rebuilds the core with antialiasing disabled, matching initial launch. Recovery logs the actual setting as `ds_video: recovery antialiasing=off`. Tests cover recovery and source ownership handoff; device performance remains unmeasured.

## Lazy native DS save previews

Native DS presentation now keeps a reference to the two packed screens already in Argon-owned MI_GFX staging. Opening the save-state menu or writing the shutdown screenshot acquires the source lease and composes the existing 512x384 preview on demand. Ordinary native presentations no longer allocate or copy an additional 384 KiB retained screenshot. Core unload does not invalidate staging; teardown clears the reference before freeing it. Generic presentation and shutdown effects invalidate the reference before overwriting staging, and generic captures still retain owned pixels for cores that emit duplicate null callbacks.

This changes only native DS save-preview tracking. Device testing should check menu previews, shutdown screenshots, effects fallback and reopening games. No speedup has been measured.

## Raster-bin experiments

`DS_R3D_BINS` selects 1 through 32 raster bins. The default remains 8. Invalid values fall back to 8 with a warning; the renderer uses at least one bin per active 3D worker. Zero 3D workers still use the existing inline renderer. Settings are read once per process, so restart Argon between tests. Startup reports `ds_raster: bins=... override=... valid=...`.

Start with `DS_R3D_THREADS=1`, `DS_2D_THREAD=1` and `DS_R3D_BINS=4`, then compare 2 and the baseline 8 with the same race and clock. Fewer bins reduce boundary scanlines and repeated setup, but delay completion of lines needed by the 2D renderer. Check speed and stutter with `ARGON_PERF_LOG` disabled, since detailed profiling changes worker overlap. No new bin default or measured improvement is claimed.

## DSperate internal symbol localization

The production shared core now links with `exports.map`, exposing only `retro_*` and keeping internal definitions local. This removes PLT indirection for internal calls without changing compiler optimization or raster arithmetic. The map is a link dependency. Host static tests are unaffected. Verify the ARM artifact with `python3 tools/check_dsperate_exports.py src/runner/dsperate/dsperate_libretro.so`.

The rebuilt core retains all 20 libretro entry points and no internal dynamic exports. Compare device frame times against the baseline with unchanged clock, threads, bins and profiling settings; also check save/load and repeated launch/unload. No device speedup has been measured.

## Opaque untextured shade/resolve fusion

The NEON renderer now constructs opaque untextured RGB-alpha records in registers during resolve, instead of writing and rereading the shaded-color span buffer. Eligibility is decided once per polygon: AA off, alpha 31, vector resolve, no texture, no shadow, and no toon/highlight blend mode. Existing depth, edge attributes, alpha-reference rejection and partial-lane masks remain in place. Depth and interpolated attribute buffers are still used; this is the first bounded fusion, not a complete raster rewrite.

Fusion is enabled by default. `DS_R3D_FUSED=0` selects the previous shading path for device A/B comparisons; restart Argon when changing it. Detailed profiling reports `3d fused shade pixels` for staged pixels taking this path, including batch padding. Compare the same warmed race, clock, threads and bins with profiling disabled.

Native NEON tests with assertions enabled verified original image goldens with 0–3 workers and fusion on/off. An additional 336 complete-image hashes matched the reference for each of bins 8 and 4, covering opacity, wireframe, alpha rejection, overlap, shadows, toon/highlight, AA and edge marking. The reusable comparison is `python3 tools/check_dsperate_fused_shade.py`, or `make -C src/runner/dsperate -f Makefile.libretro host-raster-equivalence`; it compares whichever scalar or NEON host test binary is built. Raster tests reject builds that disable their assertions. Device speed remains unmeasured.

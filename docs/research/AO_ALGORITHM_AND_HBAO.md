# FO4VR AO Algorithm And HBAO Feasibility

**Status:** classification complete; corrected SAO baseline retained; native stereo HBAO testbed built and deployed; headset result pending  
**Question:** What algorithm does vanilla FO4VR `SAO` implement, and can true HBAO be enabled without replacing it?  
**Answer:** FO4VR uses Bethesda compute **Scalable Ambient Obscurance (SAO)**. It belongs to the screen-space ambient-occlusion family, so the closest choice between `SSAO` and `HBAO` is **SSAO**. It is not horizon-based AO. Fallout 4 flat contains an NVIDIA HBAO+ host path; FO4VR removed that host path. There is no HBAO INI switch or missing-DLL activation path in FO4VR.

## Blind-audit verdicts

| Claim | Raw supporting evidence | Counterpoint tested | Verdict |
|---|---|---|---|
| The active FO4VR path belongs to the SSAO family | It reconstructs view-space positions and directly sums five local depth-sample obscurance contributions | Depth mips and rotated angular samples can superficially resemble horizon AO | CONFIRMED |
| The active FO4VR path is HBAO | No per-direction maximum horizon, retained radial horizon state, elevation-angle state, or angular horizon integration exists | Compiler optimization might obscure high-level control flow | DISPUTE: the exact instruction/dataflow graph cannot perform a horizon search |
| FO4VR has a reachable dormant HBAO backend | No HBAO/GFSDK host functions, strings, controls, or `GFSDK_SSAO_CreateContext_D3D11` import exist in FO4VR | An unnamed unused shader blob could exist in an archive | DISPUTE for any reachable or enableable engine path; an unreachable blob would not create a host backend |
| Copying `GFSDK_SSAO.win64.dll` can enable HBAO | FO4VR has no import or adapter that creates/calls the GFSDK context | The DLL is present locally | DISPUTE: DLL placement cannot recreate missing executable code |

## Exact active shader identity

Captured stock raw-AO shader:

`F:\fo4dev\PROJECT_ROCK_V2\.tmp_gpfix_fxp_extract\shader_3746_CS_0x00d420f4.dxbc`

| Property | Value |
|---|---|
| Image-space slot | 116 |
| Stage/model | compute, `cs_5_0` |
| Size | 3,892 bytes |
| FNV-1a 64 | `4A8B8CB64AC24499` |
| DXBC checksum | `E73D9A26 0C9AFE98 F628F975 0E5F8AEF` |
| SHA-256 | `36BB2AB39CC36F989B1C26C5F96F5FE7EE3C17B53130C6BC5C3A472825859EE1` |
| Thread group | `16 x 16 x 1` |
| Constant buffers | `b0[4]` |
| Inputs | `t0` depth, `t1` encoded normal, `t2` prior AO and depth, `t3` motion |
| Samplers | `s0`, `s2`, `s3` |
| Output | `u0`; AO in x and packed depth in yz |

This identity exactly matches `gpfix::fixes::isStockSaoRawAoCompute` in the current GPFIX source.

The stock blur targeted by GPFIX is 2,324 bytes, FNV-1a `5186B7FAB41E51CE`, with DXBC checksum `41398F0A 77BA0310 AF299CBC E9D4C63C`. The blur is separable and depth bilateral; it does not convert the raw estimator into HBAO.

## Exact shader-math reconstruction

The stock raw compute shader performs exactly five iterations. For iteration `i`:

- radial fraction is `(i + 0.5) * 0.2`;
- the rotated spiral angle advances by approximately `2.512` radians;
- sample distance grows radially;
- the selected depth mip is equivalent to `clamp(floor(log2(distance)) - 3, 0, 4)`;
- center and sample depth are reconstructed into view-space positions;
- `v = samplePosition - centerPosition`;
- the contribution is proportional to:

```text
max(radius^2 - dot(v, v), 0)^3
* max((dot(v, normal) - bias) / (dot(v, v) + 0.01), 0)
```

The sum is normalized by the sixth power of the radius and the configured intensity. This is a direct point-sample obscurance estimator.

After the current-frame estimate, the shader:

1. stores AO in output x;
2. packs reconstructed depth into yz;
3. reprojects the prior frame through the motion texture;
4. rejects history when motion/depth validation fails;
5. otherwise accumulates history with weight up to `0.99`.

## Head-motion AO variation

The current headset observation is not merely weaker AO at a particular pitch. The AO pattern on the same ground rocks and corner receivers **changes shape** as head rotation moves those receivers through the eye image.

The corrected raw-AO source still retained an exact deterministic screen-position dependency:

```hlsl
float2 screenPosition = eyeLocalUv * 2.0f - 1.0f;
float sampleBias =
    dot(abs(screenPosition), abs(screenPosition)) * 5.0f + depthBias;
```

The position term is zero at eye center and reaches 10 bias units at an eye corner. Because `sampleBias` directly changes whether each of the five sample contributions survives, the same world-space receiver can produce a different AO pattern solely because head rotation moves it to another eye-local pixel. This is a direct cause candidate for changing AO rather than a uniform intensity fade.

The first isolated A/B removed only that position term:

```hlsl
float sampleBias = depthBias;
```

It did not change sample count, radius, intensity, depth/normal reconstruction, packed-eye isolation, temporal accumulation, bilateral blur, or composition. The headset result was unchanged, so this deterministic position term is not the primary cause of the reported AO reshaping. The term was restored before the next A/B.

Two independent screen-anchored mechanisms remained for follow-up:

1. The five-sample spiral rotation seed is derived from `dispatchThreadId.x/y`. A receiver that moves to another pixel receives a different sample orientation.
2. The result retains up to 99% prior-frame AO through motion-vector/depth validation. Imperfect VR reprojection can drag or reshape that pixel-anchored pattern as the head rotates.

Those mechanisms must be isolated separately. Disabling both together would not distinguish changing current-frame sampling from changing temporal history.

The second A/B kept the complete temporal resource path and its stock motion/depth calculations in bytecode, but made the history weight zero for every valid positive dispatch width. Output therefore used current-frame AO only. The headset result was unchanged, eliminating temporal history/reprojection as the primary cause; stock 99% temporal accumulation was restored.

The third A/B removed only the screen-pixel hash from the five-sample spiral rotation. It retained the native `SsaoInfo.x` frame/depth seed, stock position bias, stock temporal accumulation, corrected stereo reconstruction/clamps, and bilateral blur. Its headset result was also unchanged. Commit `13a1bec` then restored the corrected runtime baseline. Position bias, temporal history, and the pixel hash are therefore independently falsified as the primary owner.

## World-anchored sample-footprint candidate — 2026-08-21

The remaining current-frame dependency is the five-point sample footprint
itself. Stock SAO chooses a camera-facing pixel spiral and scales it from
camera-forward depth:

```hlsl
radiusPixels = radius * 100.0 / centerDepth;
samplePixel = pixel + spiralOffset;
```

Even when the same receiver remains visible, HMD rotation changes its forward
depth and the world geometry represented by those five screen offsets. The
estimator therefore asks different geometry questions at different head
angles. A corrected view-space reconstruction cannot make a changing set of
sample receivers invariant.

The current GPFIX candidate keeps exactly five depth samples, the native
radius, contribution equation, mip selection, output packing, 99% validated
temporal accumulation, and bilateral blur. It changes only how each sample
receiver is selected:

1. The exact raw-SAO dispatch transactionally acquires the current scene
   camera buffer from PS `b12` and binds it at private CS `b1`. The previous
   CS `b1` binding is restored immediately after `Dispatch`.
2. The center normal is transformed to world orientation with camera rows
   `20..22`.
3. A deterministic tangent/bitangent basis is built from that world normal
   and fixed world axes.
4. The five native spiral distances are placed in that surface/world tangent
   plane.
5. Each world-oriented offset is transformed back with rows `0..2` and
   projected into the correct eye's AO rectangle.
6. A projected sample outside its own eye or outside the screen is rejected;
   it is never clamped across the stereo seam.
7. If a valid camera buffer is unavailable, CS `b1` is explicitly null and
   the shader uses the known corrected screen-space estimator for that
   dispatch. Unrelated CS state cannot masquerade as a camera matrix.

This does not add a cache and does not increase depth-fetch count. It removes
the optical-axis anchor from the current-frame sample footprint. A later
world-position AO history/cache can address genuinely off-screen samples, but
it is independent of this candidate and is not bundled into the first test.

First headset result: both eyes agreed, but all AO flickered continuously
between two positions. The fresh runtime log confirmed that the exact
world-anchored shader executed and that current scene-camera `b12` was
successfully bound; no fallback occurred. The remaining alternating input was
the native `SsaoInfo.x` frame seed. In the old path this seed dithered a
screen-space pattern. In the new path it rotated the complete surface/world
footprint every frame, while temporal rejection exposed the two positions.

The follow-up keeps the native seed only in the corrected screen-space
fallback. A valid world-anchored footprint uses a fixed golden-angle sequence.
The five sample count and their radial/azimuth distribution do not change;
only the per-frame rotation is removed from the world path.

Second headset result: removing the frame rotation stopped the two-position
description, but the complete AO footprint still moved with HMD yaw and pitch
and was materially worse than the corrected stereo baseline. The camera
source was therefore valid as a matrix but invalid as the SAO producer's
camera authority. `PS b12` was only residual pixel-shader state at compute
dispatch time.

### Exact producer-camera trace — 2026-08-22

The FO4VR Ghidra preflight passed against independently known function
`0x1429126C0`. The active CS SAO vtable `0x1430B8FD8` maps vfunction10 to
`0x1428863D0`. Exact caller disassembly at `0x142886A0E..0x142886A1A` restores
the original image-space arguments into `RDX/R8` before invoking vtable slot
`+0x48`. The callee immediately does:

```text
0x14288642A  mov rax, [r8+0x60]
0x142886436  mov rdx, [rax+0x1A0]
```

It then reads the VR stereo frustum values from that object and creates the
exact `ProjectionInfo` used by raw SAO. Consequently `[R8+0x60]` is the
authoritative camera for the depth/projection pair, not an inferred D3D state
slot. The same VR camera layout was already independently proven by the main
world and focus-shadow work: stereo frusta begin at `+0x1A0`, eye count is at
`+0x208`, and inherited `NiAVObject::world.rotate` is at `+0x70`.

The current candidate removes all `PS b12` acquisition. A guarded native hook
at exact RVA `0x028863D0` calls Bethesda first, then copies only the validated
orthonormal 3x3 camera rotation from `camera+0x70`. It computes its transpose
for world-to-view, retains both matrices in thread-local render state, and
uploads six float4 rows to a private 96-byte CS `b1` buffer immediately before
the exact raw-AO dispatch. The previous CS `b1` is restored after dispatch.
No engine camera, frustum, image-space object, or native constant buffer is
modified. If capture, orthonormality, device-buffer creation, or thread-local
availability fails, `b1` is explicitly null and the corrected stereo baseline
path runs.

Third headset result: the exact producer hook installed, captured a two-eye
camera, and bound its private rotation buffer with no fallback. AO still moved
exactly like the prior bad world-footprint build. This proves that the camera
source was not the remaining problem. Projecting the sparse five-point SAO
footprint through a surface tangent plane is itself incompatible with the
stock estimator and is fully falsified.

Commits `9d453b8`, `7018c75`, and `16126e3` are superseded. The native hook,
camera capture, private `b1`, shader semantic, tangent-plane projection, and
world-footprint verifier were removed together. The built/deployed runtime is
again byte-identical at the SAO source/verifier boundary to the stereo-correct
baseline at `669b6a8`.

### Remaining architecture boundary

The exact stock raw shader confirms that the remaining variation is inherent
to selecting five camera-facing depth pixels. Perfect head invariance cannot
be obtained by rotating those five offsets with a camera matrix. Two viable
new designs remain:

1. A rotationally symmetric estimator with more depth directions. This keeps
   no persistent world state but increases raw-AO texture fetches and GPU cost.
2. A world-position temporal cache/reprojection path. This retains the current
   five-fetch estimator but adds private history/geometry storage, matrix
   reprojection, rejection logic, and memory bandwidth.

The stock temporal block at instructions `98..116` also requires a separate
resource-ownership trace before modification. It decodes depth from history
`yz`, compares it with sampled history `w`, and writes output `w=1`; the
meaning of `t2.w` depends on which ping-pong resource producer owns it. The
instruction sequence alone does not justify replacing that comparison with
current depth or changing the output channel.

## Existing-history world reprojection candidate — 2026-08-22

The raw `t2` contract already supplies prior AO in `x` and prior packed depth
in `yz`. A new private texture cache was therefore unnecessary for the first
history-anchoring test. This candidate left the complete five-sample
current-frame estimator byte-for-byte equivalent at source level and changes
only history lookup/validation when exact camera history exists.

The exact SAO vfunction10 hook captures `NiAVObject::world.rotate` at `+0x70`,
world translation at `+0xA0`, and the effect ping-pong phase at `effect+0x110`.
The phase toggles once per complete effect invocation and remains constant
across its internal passes, so it moves current camera state to previous state
exactly once per frame rather than once per dispatch. CPU code reduces the two
camera transforms to:

```text
P_previous = R_previous^T * R_current * P_current
           + R_previous^T * (T_current - T_previous)
```

Three rotation rows plus translation/availability occupy a private 64-byte
CS `b1`. For each raw-AO receiver, the shader reconstructs current view
position exactly as before, transforms it to previous view, projects it into
the same previous eye, and samples existing `t2`. It compares the projected
previous view depth with packed history `yz`; the ambiguous stock history `w`
comparison remains only in the baseline fallback. The difference between
engine motion and camera-predicted motion supplies residual motion rejection
for moving objects. Both possible vector sign conventions are tested and the
smaller residual is used. Off-screen, cross-eye, invalid-depth, missing-frame,
camera-switch, and buffer failures use the original stereo-correct motion-
vector path.

This candidate adds no AO texture, no AO depth fetch, and no persistent GPU
surface. It replaces history coordinates only; current AO sample count,
radius, bias, intensity, screen-position term, temporal weight, dark-history
rejection, packing, horizontal/vertical blur, and composition remain intact.

### Runtime verdict: falsified and removed

The fresh runtime log proved the complete candidate was active. The exact
native hook installed at RVA `0x028863D0`, captured a two-eye phase-1 camera,
bound private CS `b1`, and executed the 8,820-byte replacement shader with
FNV-1a `9AE3091E7C1DA7DB`. This excludes stale deployment, stock fallback, and
missing camera history as explanations for the headset result.

Headset qualification reported a small improvement over the immediately
preceding attempt but materially worse AO than the proven stereo-correct
baseline. The candidate is therefore falsified. Commit `94c68b1` is
superseded. The native hook, camera history, private constant buffer, shader
semantic, custom history projection and candidate verifier were removed as
one unit. The raw SAO source and verifier are again exact matches for the
baseline at `1aa1668`/`669b6a8`: 5,936-byte shader, SHA-256
`5A0373B4AC810C4ABC392D3887D4BB916A798DE6AA63BFF140A9D0F49E6A53EE`,
with only `b0`, `s0/s2/s3`, `t0-t3`, `u0`, and `16x16` in the contract.

### Why this is not HBAO

Horizon AO must retain a maximum horizon/elevation for each azimuth while stepping outward, then integrate the occluded angular interval. This shader has:

- one independent contribution per spiral point;
- no per-azimuth state;
- no maximum-horizon reduction;
- no elevation-angle state;
- no angular horizon integration;
- no precomputed horizon input.

Depth mips, normal reconstruction, and a rotated sampling pattern do not by themselves make an algorithm horizon-based.

## FO4VR native ownership

All addresses below are FO4VR absolute virtual addresses from the local Ghidra image.

| Item | Address | Verified behavior |
|---|---:|---|
| `ImageSpaceEffectScalableAmbientObscuranceCS` constructor | `0x1428852B0` | Installs the CS SAO effect; enabled state comes from renderer config byte `+0x32` and internal state |
| SAO CS vtable write | `0x1428852D0` | Writes vtable `0x1430B8FD8`, the exact vtable GPFIX validates for effect slot `0x47` |
| Image-space factory | `0x1427B1730` | Calls the CS constructor at `0x1427B2324` |
| Raster SAO constructor | `0x142909660` | A separate Bethesda scalable-obscurance implementation, not evidence of HBAO |
| SAO help string | `0x142CD2630` | `sao - Scalable ambient obscurance settings` |
| `bVrAllowSAO:VRDisplay` string | `0x1430B9658` | VR gate name |
| `bSAOEnable:Display` string | `0x1430B9670` | SAO enable name |

Additional native strings identify SAO raw, final, Z, direct, asynchronous, radius, bias, and intensity controls. FO4VR contains ScalableAmbientObscurance and older generic AmbientOcclusion classes, but no HBAO/NVHBAO host, controls, or GFSDK import.

## Exact flat Fallout 4 comparison

The flat Ghidra image was independently identified as `Fallout4.exe`; it was not inferred from the VR image.

| Flat component | Address / identity | Verified behavior |
|---|---|---|
| GFSDK import | `GFSDK_SSAO_CreateContext_D3D11 -> EXTERNAL:00000297` | Present in flat; absent in VR |
| HBAO initialization function | `0x141D17460` | Calls the import at `0x141D1799A` with D3D11 device, context output, allocator callbacks, and version tuple `{3,1,0x01313EF1}`; copies parameter block on success |
| NVIDIA HBAO renderer | `0x142851220` | Builds camera/input state, resolves resources, and calls opaque context vtable slot `+8` with immediate context, HBAO inputs/parameters/output, mode 3 |
| `NVHBAO::QEnabled` | `0x14284D180` | Requires both a non-null GFSDK context and the flat HBAO enable byte |

Flat PDB data explicitly names `DrawWorld::NvidiaHBAO`, `NVHBAO::QEnabled`, `UpdateHBAOSettings`, and radius, bias, power, coarse/detail AO, blur, depth-threshold, depth-clamp, and profile settings. These do not map into the local FO4VR database.

A local copied `GFSDK_SSAO.win64.dll` is 550,400 bytes with SHA-256 `8FBDE3CE18573CA5B8E5045EA924CF3E09E59C42B945348263201E41A204CAB2`. Its presence does not make FO4VR import or call it.

## Feasible implementation paths

### Preferred GPFIX experiment: `HorizonAOExperimental`

This is an HBAO-style replacement estimator, not NVIDIA HBAO+.

- Add a hot algorithm mode: `CorrectedSAO` or `HorizonAOExperimental`.
- Keep corrected SAO as startup/default and fail-closed fallback.
- Compile a second raw-AO compute shader with the same resource, thread-group, stereo-atlas, output, packed-depth, temporal, and blur contracts.
- Replace only the five-point obscurance estimator.
- For each stable eye-local azimuth, take multiple radial samples, reconstruct the sample position, compute elevation relative to the normal-defined tangent plane, retain the greatest valid horizon for that azimuth, and integrate the occluded angular interval with bounded distance attenuation.
- Never allow sample coordinates, horizon state, history, or blur taps to cross the packed-eye boundary.
- Initially use fixed compile-time direction/step counts and the existing radius, bias, and intensity meanings. If extra runtime controls become necessary, bind a private `b1` only around the exact raw-AO dispatch and restore previous D3D state.
- Create/retain corrected-SAO and horizon shader objects when the exact stock shader is intercepted. At `CSSetShader`, bind the mode-selected object. If horizon shader creation or ownership fails, bind corrected SAO.

Required tests include exact resource/thread/output contract, identical-eye symmetry, other-eye isolation, seam isolation, flat-plane neutrality, contact/corner monotonicity, finite invalid-depth behavior, parameter monotonicity, and preservation of depth packing and temporal rejection.

Cost warning: current SAO takes five estimator depth samples. An `8 azimuth x 4 step` prototype takes 32, approximately 6.4 times as many estimator fetches at the same resolution. Resolution, sampling fidelity, or temporal quality must not be reduced without explicit approval. GPU timings and headset comfort validation are required before choosing a production sample count.

### Larger alternative: restore exact NVIDIA HBAO+

This requires reconstructing the flat adapter, not copying a DLL:

- explicit DLL/export/version validation;
- context creation, destruction, and D3D device-reset ownership;
- verified opaque GFSDK descriptor layouts;
- one invocation per eye with eye-specific projection and depth viewport;
- private AO outputs and atomic two-eye composition;
- full D3D state restoration;
- corrected-SAO fallback on any failure.

A single packed-atlas invocation with one projection is not stereo-correct. Authoritative local GFSDK ABI/header data or deeper flat-binary reconstruction is still required, and redistribution constraints would need separate review.

## Remaining unknowns

- The proprietary GFSDK descriptor layouts and exact HBAO+ internals have not been recovered.
- The live `b0` semantic ranges should be captured before exposing controls beyond preserved radius/bias/intensity.
- The cost and comfort of a horizon estimator at the live packed-eye resolution require GPU timing and headset qualification.
- The legacy generic VR AmbientOcclusion class has not been exhaustively classified, but it is not the active `bVrAllowSAO` effect slot and provides no evidence of an enableable HBAO backend.

## Runtime results

Screen-position-bias A/B `19c41ac`, temporal-history A/B `46cf8db`, and
screen-pixel sample-rotation A/B `f5142ad` produced no useful headset change.
World-tangent footprint candidates `9d453b8`, `7018c75`, and `16126e3` were
materially worse even with the exact producer camera. Existing-history world
reprojection `94c68b1` was proven active but was also worse than baseline. All
candidate hooks, private buffers, shader semantics, and replacement math have
been removed. The deployed code is again the stereo-correct SAO baseline; no
claim is made that its remaining view-dependent five-sample variation is
fixed.

## Native stereo HBAO testbed — 2026-08-23

The exact flat Fallout 4 INI gate is:

```ini
[NVHBAO]
bEnable=1
```

The flat executable also contains `fRadius`, `fBias`, `fPowerExponent`,
`bBlurEnable`, blur radius and sharpness, coarse/detail AO, depth clamp,
depth threshold, and background-AO settings in the same `NVHBAO` section.
This complete string family is absent from `Fallout4VR.exe`. Both executables
contain `bSAOEnable:Display`; in VR that key controls Bethesda SAO and does not
construct the missing NVIDIA context. Flat imports
`GFSDK_SSAO_CreateContext_D3D11` and calls it from `0x141D1799A`; VR has no
equivalent import. Flat `DrawWorld::NvidiaHBAO` at `0x142851220` invokes the
context vtable at `+0x8`. This is structurally different from Godrays, whose
GFSDK imports and host calls remained in VR.

GPFIX now provides a native horizon-based replacement for the exact raw-AO
compute slot. It is not branded HBAO+ and does not use or guess NVIDIA's
proprietary descriptor ABI. The estimator uses eight fixed eye-local azimuths
and four radial depth steps per azimuth. It retains a maximum attenuated
horizon for each direction and integrates projected occlusion between the
surface tangent and that horizon. All sample coordinates remain inside the
source eye. The existing packed depth, motion/depth-validated 99% temporal
accumulation, stereo-safe horizontal blur, vertical blur, and final Bethesda
composition remain in place.

The generated shader contract is `cs_5_0`, `b0[4]`, `s0/s2/s3`, `t0-t3`,
`u0`, and `16x16`, exactly matching the current raw-AO host boundary. The
shader is 42,284 bytes with SHA-256
`2726A83168A8702311F38DFB395FE5C8B0E65D4E4CFA4B6FB01E3508C7CB9E1E`.
It performs 32 estimator depth samples instead of SAO's five and therefore
has an expected material GPU cost increase; no resolution or fidelity was
reduced to hide that cost.

The runtime retains three compute variants for each exact SAO shader owner:
corrected SAO, HBAO, and stock. The horizontal-blur HBAO variant uses the
existing corrected bilateral blur. Selection occurs at `CSSetShader` and is
hot after the new DLL is loaded:

```ini
[SAO]
bEnableStereoFix=1
bUseHBAO=1
```

- `bEnableStereoFix=0`: complete stock SAO raw/blur pair.
- `bEnableStereoFix=1`, `bUseHBAO=0`: corrected Bethesda SAO.
- `bEnableStereoFix=1`, `bUseHBAO=1`: native horizon-based AO.

If HBAO shader creation fails at runtime, the HBAO slot aliases corrected SAO
and logs the fail-closed fallback once. The active test configuration uses the
normal game world, not either reflection-isolation world.

### First headset result and intensity-domain correction

The first headset A/B proved that the HBAO shader was active and materially
different from corrected SAO and disabled AO. Its horizon response was far too
strong: shelving, ceiling, floor, and distant contacts were driven close to
black. The cause was parameter-domain mismatch. `SsaoInfo.w` is calibrated for
Bethesda's very small sixth-power-weighted five-sample SAO sum, while HBAO
produces a normalized projected-horizon integral. Directly applying the same
gain over-amplified HBAO.

The correction preserves all eight directions, four radial steps, horizon
selection, distance attenuation, radius, native intensity ownership, temporal
behavior, and blur. It maps the native intensity into the HBAO domain with a
fixed `0.25` gain. The recalibrated shader remains 42,284 bytes and has
SHA-256 `8B317CE0C3B442646002827E26C25B8E82A84973C6A788C5D3D59DD7E81E673A`.

## Community Shaders and Open Shaders AO references — 2026-08-23

The local `package/Shaders/ISSAO*.hlsl` files in Skyrim Community Shaders and
Open Shaders are primarily source reconstructions of Skyrim's existing SAO
camera-depth, blur, and composite passes. They do not contain the important
enhanced estimator.

The useful reference is each project's `Screen Space GI` feature. Both carry
an Intel XeGTAO-derived horizon/visibility implementation under an MIT shader
license, with additional project edits. The surrounding repositories are
GPLv3. Algorithmic reimplementation is viable; direct source reuse must retain
the applicable MIT notice and remain compatible with the destination license.

The mature core differs from the first GPFIX HBAO prototype in several
important ways:

1. It evaluates a number of view-space slices rather than treating every
   azimuth as an unrelated maximum-horizon scalar.
2. Each slice projects the surface normal into the slice plane and measures
   the normal angle. This makes the horizon integral relative to the actual
   receiver orientation rather than only `dot(sampleDirection, normal)`.
3. It samples both sides of every slice with a quadratic radial distribution,
   a quasi-random R1 step offset, and distance-derived depth mip selection.
4. Each sample produces a front/back angular interval using a configurable
   surface thickness. The interval is quantized into a 32-bit visibility mask.
   Sample masks are unioned, so overlapping occluders cannot be counted more
   than once. This directly limits the layered over-occlusion visible in the
   first GPFIX HBAO screenshot.
5. Final angular coverage is normalized across slices, depth-faded, and shaped
   with an independent AO power curve. Radius, thickness, power, depth fade,
   sample directions, and steps are separate controls rather than being forced
   through Bethesda SAO's intensity domain.
6. The complete feature has temporal disocclusion checks, an edge/normal-aware
   spatial denoiser, and VR stereo-reprojection/synchronization passes. Its VR
   logic uses mono noise coordinates for corresponding pixels, reconstructs a
   sample with the eye that owns it, transforms accepted cross-eye samples
   through world space, rejects depth-disagreeing cross-eye surfaces, and can
   blend reprojected AO only where bilateral depth/edge validation passes.

Representative local VR defaults are three slices and six steps. Because each
slice marches both directions, that is 36 depth samples, close to GPFIX HBAO's
32. Open Shaders defaults to half resolution with temporal denoising and blur;
the local Skyrim Community Shaders branch defaults to full resolution with a
different VR performance/foveation policy. GPFIX must not silently adopt
either resolution tradeoff. Its first GTAO candidate can remain full
resolution and reuse FO4VR's existing depth mip chain, normal input, temporal
history, and corrected bilateral blur.

Recommended GPFIX architecture:

- retain stock SAO, corrected SAO, and the existing HBAO shader unchanged;
- add a separate `GTAO` raw-AO compute variant for a clean headset A/B;
- begin with three slices x six steps, two-sided quadratic sampling, projected
  normal angle, thickness interval, and 32-bit union mask;
- preserve the exact FO4VR `b0`, `t0-t3`, `s0/s2/s3`, `u0`, packed-depth,
  temporal, blur, and composition contracts;
- do not add cross-eye sharing in the first estimator. Samples remain strictly
  eye-local. A later depth-validated stereo synchronization pass requires
  verified per-eye camera matrices and separate ownership analysis;
- expose radius/thickness/power only after their private constant-buffer
  ownership and live ranges are implemented transactionally.

This route is not dependent on NVIDIA. HBAO+ remains a highly optimized and
mature proprietary implementation, but XeGTAO supplies a public, extensively
developed visibility model with the specific thickness, overlap, denoising,
and VR ideas missing from the initial GPFIX prototype.

### AO-only GTAO testbed implementation

GPFIX now retains a fourth SAO compute variant: AO-only GTAO. No GI radiance,
color history, indirect-lighting buffer, or GI composition was added. The raw
estimator uses three slices, both sides of every slice, and six quadratic
radial steps per side: 36 bounded depth samples. It projects the receiver
normal into each view-space slice, constructs a front/back angular interval
from a thickness equal to one eighth of the native AO radius minus native
bias, quantizes intervals into 32 sectors, and unions them before counting
coverage. Samples outside the source eye are rejected rather than clamped or
shared across the stereo seam.

The implementation uses corresponding eye-local coordinates and the native
frame seed for spatiotemporal slice/step noise. The complete stock temporal,
packed-depth, corrected horizontal blur, vertical blur, and final composition
contracts remain unchanged. The generated shader is 13,188 bytes with
SHA-256 `FC8972FE006F8FBE0CD0FB2992E5128A23D5AE47E034CC8C230345EF1AE1B4BE`.
Its exact host contract remains `cs_5_0`, `b0[4]`, `s0/s2/s3`, `t0-t3`,
`u0`, and `16x16`.

The active selector is:

```ini
[SAO]
bEnableStereoFix=1
bUseHBAO=0
bUseGTAO=1
```

`bUseHBAO` and `bUseGTAO` are transactionally mutually exclusive. Either
custom shader falls back to corrected SAO if its D3D creation fails. The
Intel XeGTAO and Shader Fast Math MIT notices are retained in
`licenses/GTAO_THIRD_PARTY_NOTICES.txt` and staged beside the plugin.

### First GTAO headset result: grazing planar self-occlusion

The first GTAO screenshot showed correct normal-facing walls but severe black
coverage when the same planar wall was viewed at a grazing angle. This is a
depth-precision self-occlusion failure: quantized neighboring points on an
oblique plane can straddle the receiver and create a false front/back
thickness interval.

The reference XeGTAO integration compensates by moving only the AO receiver's
view-space depth slightly toward the camera before constructing horizon
vectors. GPFIX now applies the same FP16-oriented `0.99920` scale to the GTAO
center depth. The native sampled depth used for packing and temporal history
is unchanged. Radius, sample positions, thickness, visibility masks, output
intensity, blur, and all other AO modes are unchanged for this isolated A/B.
The corrected GTAO shader is 13,216 bytes with SHA-256
`A2330E51A94E6630285225C3D2599088E802B7C17EF04AA7F99AD5999D155598`.

The headset result was unchanged: grazing walls still became black. Center
depth precision is therefore not the primary owner. The next isolated change
restores FO4VR's native receiver-plane bias to the GTAO visibility path. A
sample now contributes an angular interval only when
`dot(samplePosition - centerPosition, centerNormal)` exceeds the native depth
and SAO bias. Coplanar samples are treated as the same wall instead of an
occluder. The visibility mask, thickness, sampling, output gain, and all other
AO modes remain unchanged. This shader is 13,520 bytes with SHA-256
`F9BCCEFDE479DE5BEB4A3820ABD977EA4AC7B4755EF00ABECEB4F970EFFB56C4`.

The headset result remained bad and the hard receiver-plane cutoff introduced
left/right divergence. A sample near the threshold could be accepted in one
eye and rejected in the other, producing different visibility masks. That
discrete per-sample rejection was removed.

The next candidate applies a continuous screen-space reliability function to
the completed GTAO result. `dot(centerNormal, viewVector)` is mapped smoothly
from zero reliability at `0.10` to full reliability at `0.50`. Front-facing
surfaces are unchanged. As a receiver becomes nearly parallel to the view,
GTAO fades toward neutral accessibility because the depth buffer cannot
reliably distinguish surface slope from foreground thickness there. The fade
is continuous per receiver rather than a binary decision per sample, reducing
stereo divergence. The corrected shader is 13,440 bytes with SHA-256
`4341289C6647B3552104D498128F710A2DA3854725AA195102EB969F3E53E630`.

### Standalone full-resolution stereo GTAO — 2026-08-25

The final single-slot headset result still rotated with the HMD and drove
grazing walls black. The old architecture was removed rather than tuned
again. The Bethesda raw-AO slot exposed depth, encoded normals, history,
motion, one output, and one half-resolution dispatch, but it did not own the
multi-pass resources needed for stable GTAO.

Commit `41d233d` replaces that mode with a GPFIX-owned seven-pass pipeline:

1. full-resolution visibility-bitmask GTAO;
2. depth/normal-validated temporal accumulation with neighborhood clamping;
3. horizontal edge-aware denoise;
4. vertical edge-aware denoise;
5. edge-aware downsample to the Bethesda AO extent;
6. two-eye matrix reprojection and depth/normal-validated stereo sync;
7. exact Bethesda AO/depth output packing.

The pipeline copies the exact live `t0` depth/mip resource and `t1` normal
resource into private textures. It allocates private full-resolution raw,
history, and denoise resources and private half-resolution resolve/sync
resources. The old `GtaoRawAOCS.hlsl` shader and its fourth raw-SAO shader
variant were deleted, so there is no duplicate production path.

The estimator now samples continuous full-resolution coordinates. It also
reads each sample's matching normal and continuously collapses the assumed
back-face thickness interval when the sample is on the same tangent plane as
the receiver. This is the direct correction for the quantized coplanar-wall
failure; it does not fade AO based on the receiver's view angle.

FO4VR's SAO producer exposes one six-float frustum, not two eye matrices.
Ghidra verification of `0x1428863D0` confirmed this. The exact two-eye current
and previous matrices are instead captured from the mapped shader camera
`b12`. GPFIX uses the locally verified FO4VR 0x4D0-byte camera prefix,
qualifies the live constant-buffer identity at the SSLR scene-camera bind,
and copies only validated mapped uploads before `Unmap`. This supplies the
current/previous unjittered view-projection matrices, inverse view, and both
eyes' current/previous position adjustments without reading or modifying
engine objects.

The exact engine raw-AO dispatch remains the insertion boundary. When GTAO is
enabled, GPFIX binds corrected SAO as the engine fallback, executes the
private pipeline, restores all touched compute state, and suppresses only the
raw dispatch after a successful private resolve. Missing camera data,
unexpected texture dimensions/formats, incomplete bindings, resource-creation
failure, or state-capture failure executes corrected SAO for that frame.

The Release DLL was built and auto-deployed with SHA-256
`D1FDF872E33B261AC25AADA3F09463672A9E0B1D285419B873569DEB1AC31516`.
The active selector remains:

```ini
[SAO]
bEnableStereoFix=1
bUseHBAO=0
bUseGTAO=1
```

Runtime headset qualification is pending. The first log must show camera-b12
qualification, the first validated two-eye frame, and the first standalone
GTAO execution. If any of these are absent, the logged fail-closed reason is
the next diagnostic authority.

### Unified AO mode selector — 2026-08-25

Commit `a17fc7b` removes the overlapping `bEnableStereoFix`, `bUseHBAO`, and
`bUseGTAO` policy fields. One typed, hot-reloaded selector now owns the full
AO algorithm choice:

```ini
[SAO]
# 0=vanilla SAO, 1=corrected stereo SAO, 2=HBAO, 3=standalone GTAO.
iMode=3
```

The old keys are no longer part of the supported parser contract. This
removes invalid Boolean combinations and hidden precedence rules. The active
production INI was updated in place to mode 3. The deployed DLL SHA-256 is
`6E55E42B4D0EC3EFFF355FB5352181D89FDC20F1ECDBC4A685259F13029B823D`.

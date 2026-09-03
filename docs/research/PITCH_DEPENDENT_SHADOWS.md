# FO4VR Pitch-Dependent Directional Shadows

**Status:** removed from the current symptom after headset isolation; all GPFIX directional-shadow diagnostics removed and stock bytecode restored  
**Observed behavior correction:** ordinary directional shadows remain stable in the reported scene. The moving/changing signal previously described as a shadow was AO and reflection content on the same receivers.

## Current verdict

The directional-light shaders contain real VR-specific cutoff and radial-fade mechanisms, but they are not established as the cause of the current visual complaint. The latest headset isolation distinguishes stable cast shadows from changing screen-space AO/reflections. Accordingly, GPFIX no longer patches or captures directional-shadow shaders. This ledger retains the binary findings so they are not rediscovered if a separate shadow-only defect is reproduced later.

The active ordinary deferred directional-light pixel shader contains a **VR-only final-cascade cutoff**. It compares reconstructed camera-forward/view depth against `CB2[12].y`; when the comparison fails, it forces the shadow factor fully lit. Because camera-forward depth rotates with the HMD, the cutoff plane rotates with head pitch. Flat Fallout 4's corresponding permutation does not contain this explicit final cutoff.

Both flat and VR also contain a separate high-power radial/distance fade. It is based on reconstructed position magnitude and should be rotation-invariant for a fixed world receiver if reconstruction is correct. The two terms must be tested separately.

The earlier composite visual appeared stronger while looking generally **toward the sun**, but later isolation showed that the changing pixels were AO/reflections rather than ordinary cast shadows. That observation must not be used as evidence for shadow-atlas under-coverage.

The native cascade producer consumes `NiCamera + 0x200`, but constructor analysis proves that this pointer is the extra combined/cyclopean frustum record allocated for a stereo camera, not one eye selected accidentally. Replacing it with another guessed two-eye union is therefore not the first fix.

## Blind-audit verdicts

| Candidate | Supporting evidence | Disconfirming evidence / counterpoint | Verdict |
|---|---|---|---|
| VR-only final-cascade cutoff rotates with HMD pitch | Exact active shader comparison uses reconstructed camera-forward depth; failure writes fully lit | Ordinary cast shadows were stable in the isolated headset observation | CONFIRMED mechanism; NOT ESTABLISHED as cause of current symptom |
| Screen-edge vignette fades regular shadows | No direct screen-coordinate edge fade exists in the pass | A radial position fade exists, but it is not a screen-edge vignette | DISPUTE |
| Shadow temporal history is mis-reprojected | Pass has no history texture or temporal input | Other shadow stages could be temporal, but this exact ordinary directional consumer is current-frame | DISFAVORED |
| Cascade builder accidentally uses one eye's frustum | It receives a single camera/frustum pointer and no explicit eye index | `NiCamera` allocates an extra frustum for stereo and points `+0x200` at that final record | DISPUTE for the `+0x200` pointer-selection theory |
| Combined-frustum bounds are still insufficient | Earlier composite behavior was sun-direction-relative | Replay showed better bottom-center atlas coverage in the alleged failing orientation, and the changing signal was later identified as AO/reflections | DISFAVORED for the current symptom |
| High-power radial fade contributes | Exact fade block exists in both active consumers and in flat/VR comparison shaders | Ordinary cast shadows were stable in the isolated headset observation | CONFIRMED mechanism; NOT ESTABLISHED as cause of current symptom |
| Behavior is entirely intended CSM movement | View-aligned CSMs legitimately move with the camera | Explicit VR-only view-depth cutoff can prematurely force receivers fully lit | PARTIAL; intended map movement does not explain all observed fade |

## Exact executing directional-shadow consumers

The runtime shader census distinguishes shader creation from actual draw execution. The originally analyzed 26,152-byte permutation was created three times but recorded zero executions in the failing run. Two other exact shaders executed once per observed frame while reading full-resolution scene depth and the live `8192 x 8192`, two-layer directional-shadow array.

### Active directional-light consumer

Authoritative VR blob:

`F:\fo4dev\PROJECT_ROCK_V2\.tmp_gpfix_fxp_extract\shader_3089_PS_0x00a2694c.dxbc`

`shader_3090_PS_0x00a28e28.dxbc` is byte-identical.

| Property | VR value |
|---|---|
| Stage/model | pixel, `ps_5_0` |
| Size | 9,388 bytes |
| FNV-1a 64 | `2BF99E4AE72E5F31` |
| DXBC checksum | `EE23B97E 314D542D E122666D C065151F` |
| SHA-256 | `E3CFEE84B3481A153FAD02FA5F65C359684C862396DDE526C9FAA07A13D303B2` |
| Runtime census | 130 binds and 130 executions in the identifying run |
| Inputs | `SV_POSITION`, `EYEINDEX` |
| Constant buffers | `CB2[46]`, `CB8[1]`, `CB12[51]` |
| Resources | `t0..t3`, comparison-sampled `Texture2DArray t5` with `s5` |

This shader performs stereo position reconstruction, two-cascade selection/blending, 3x3 PCF, the VR-only final-cascade cutoff, the high-power radial fade, and directional diffuse/specular lighting using the per-eye sun/light direction from `CB2[eye + 1]`. The final-cascade comparison is native instruction 115; the radial fade is instructions 164 through 170.

### Active shadow-only consumer

Authoritative VR blob:

`F:\fo4dev\PROJECT_ROCK_V2\.tmp_gpfix_fxp_extract\shader_3008_PS_0x008f4408.dxbc`

`shader_3016_PS_0x0090f240.dxbc` is byte-identical.

| Property | VR value |
|---|---|
| Stage/model | pixel, `ps_5_0` |
| Size | 3,248 bytes |
| FNV-1a 64 | `DFF7DBF20EFC4F47` |
| DXBC checksum | `CEC6CF8A 1CD4D0D4 D034908A 80A9EBDD` |
| SHA-256 | `01F79A515E3DD40DE31B56EE49E2FCEE079FC97D9550C8E28A17EFD2139BC1D0` |
| Runtime census | 130 binds and 130 executions in the identifying run |
| Constant buffers | `CB2[46]`, `CB8[1]`, `CB12[48]` |
| Resources | `t1..t3`, comparison-sampled `Texture2DArray t5` with `s5` |

This smaller consumer samples one cascade and applies the same radial fade, but it does not contain the explicit final-cascade cutoff. It must remain stock during the first active-permutation cutoff A/B so that a changed result can be attributed cleanly.

## Created but inactive sibling initially analyzed

Authoritative VR capture:

`F:\fo4dev\PROJECT_ROCK_V2\.tmp_gpfix_fxp_extract\shader_3105_PS_0x00a55748.dxbc`

| Property | VR value |
|---|---|
| FXP permutation | `0x01200202` |
| Stage/model | pixel, `ps_5_0` |
| Size | 26,152 bytes |
| DXBC checksum | `12280787 D2A5110C 820F4337 51C84648` |
| SHA-256 | `EFF05A31148F03D6BCC525A1AB130C0150B12BCDA4FB5AEB2014A97A43A92625` |
| Equivalent duplicate captures | shader indices 3108 and 3187 |
| Inputs | `SV_POSITION`, `EYEINDEX` |
| Constant buffers | `CB2[46]`, `CB8[1]`, `CB12[51]` |
| Depth | `t3` |
| Cascaded shadow map | comparison-sampled `Texture2DArray t5` with `s5` |

The inactive sibling reconstructs each eye separately using:

- `CB12[eye * 4 + 32 .. 35]` for normal-depth inverse projection;
- `CB12[eye * 4 + 40 .. 43]` for the sky/far-depth branch;
- `CB2[eye * 12 + 13 .. 18]` for eye-specific cascade transforms.

### VR-only final-cascade cutoff in the inactive sibling

At native instruction number 119:

```text
lt r6.z, r2.y, cb2[12].y
```

`r2.y` is reconstructed camera-forward depth. When the predicate is false, the control flow makes the receiver fully lit instead of retaining the final cascade. This establishes an HMD-oriented plane rather than a stable world-space or atlas-edge validity test.

### Shared radial/distance fade in the inactive sibling

Around native instructions 172 through 178, both flat and VR compute a shape approximately equivalent to:

```text
x = saturate(dot(P, P) / CB2[42].x)
shadowConfidence = 1 - x^8
```

The pass later blends toward fully lit as confidence decreases. This term is independent of the VR-only final-cascade cutoff and must not be changed in the same experiment.

## Exact flat comparison

Corresponding flat capture:

`F:\fo4dev\PROJECT_ROCK_V2\Docs\FO4VR_STEREO_VISUALS_RESEARCH\evidence\focus_shadow_shaders\flat_extracted\shader_3224_PS_0x00926034.dxbc`

| Property | Flat value |
|---|---|
| Size | 24,428 bytes |
| DXBC checksum | `830429A1 8DE0958E 8432A930 41A8F1F5` |
| SHA-256 | `79B9DBC5D752259B10A4A5E2C8683662E7A7004B9E602CE8D1F403A5126113DC` |

The flat permutation retains the final cascade beyond its overlap logic and has no equivalent explicit view-depth cutoff. It still contains the separate radial/distance fade, which is why the cutoff and radial fade can be distinguished rather than attributed generically to CSM policy.

## Native cascade producer and staging

All addresses below are FO4VR absolute virtual addresses unless an RVA column is shown.

| Function / write | VA | RVA | Verified behavior |
|---|---:|---:|---|
| Cascade producer | `0x14290DBD0` | `0x290DBD0` | Builds light-space cascade bounds, cameras, crops, and texel quantization from one combined camera source |
| DFLight slot-3 setup | `0x142922810` | `0x2922810` | Stages ordinary directional-light constants/resources |
| General camera/projection builder | `0x14286F350` | `0x286F350` | Builds projection data from a seven-float frustum and camera transform |
| Split write | `0x14290E781` | `0x290E781` | Writes owner `+0x240 + i*4` |
| Six bounds write | `0x14290EA2B` | `0x290EA2B` | Writes owner `+0x250 + i*0x18` |
| Cascade camera transform region | `0x14290EBAC` | `0x290EBAC` | Begins per-entry camera transform setup |
| Texel quantization scale | `0x14290EFB1` | `0x290EFB1` | Writes entry `+0xE0` scale used for stabilization |
| Crop write | `0x14290F591` | `0x290F591` | Writes camera `+0x214 .. +0x220` |

Producer owner layout observed in the function:

| Field | Meaning |
|---:|---|
| `+0x190` | cascade count |
| `+0x198` | cascade entries |
| `0x110` | entry stride |
| entry `+0x40` | cascade camera |

The producer uses one combined camera source and does not take an explicit eye index. This is not automatically defective because the map can be conservative/cyclopean and the lighting shader applies per-eye transforms.

## Why `NiCamera + 0x200` is not one eye

`NiCamera::NiCamera` at `0x141C2BAD0` takes an eye/view count. For count greater than one it:

1. allocates the first seven-float frustum array with `count + 1` entries, stride `0x1C`;
2. allocates the eye-specific vector/matrix arrays with only `count` entries;
3. stores the original count at camera `+0x208`;
4. points camera `+0x200` at the last record of the expanded frustum array.

For a two-eye camera, `+0x200` therefore points at the third, extra frustum record. Camera setup and culling functions pass this seven-float record as the combined/cyclopean frustum, while the eye-specific arrays remain available separately beginning at camera `+0x1B8`.

This rejects the tempting first patch of fabricating another stereo union at the cascade builder. It does not prove that all writes to the combined record are mathematically conservative at every pose; only pitch-paired live constant capture or complete producer reconstruction can prove coverage.

## Isolated diagnostic order

### A/B 1: remove only the VR final-cascade cutoff

Patch only the exact VR shader identity and only instruction 119/control flow needed to keep the final cascade eligible. Preserve:

- per-eye reconstruction and matrices;
- cascade selection and overlap transition;
- PCF sampling/filter quality;
- atlas layer selection;
- radial/distance fade;
- shadow-map producer and texel snapping.

Interpretation:

- moving lower/periphery fade disappears: VR-only cutoff is the primary defect;
- cutoff disappears but receivers become fully lit in another pattern: atlas coverage or border sampling was previously hidden;
- behavior is unchanged: isolate the radial/distance fade next.

The implementation must verify exact size, stable hash, DXBC checksum, input/resource contract, and expected original instruction tokens before patching, then repair the DXBC checksum. Any mismatch returns stock bytecode unchanged.

Implemented diagnostic transformation:

```text
Stock:
0304001F 0010002A 00000006    if_nz r6.z

Diagnostic:
0304001F 00004001 3F800000    if_nz l(0x3f800000)
```

Only file offsets `0x4EF8` and `0x4EFC` change before checksum repair. The comparison at instruction 119 remains byte-for-byte stock; only its immediately following branch predicate becomes true. This is cleaner than repointing the threshold to another constant because it makes no assumption about constant units.

Validated diagnostic identity:

| Property | Value |
|---|---|
| Size | 26,152 bytes, unchanged |
| DXBC checksum | `C8ADE5CF 22360E47 DF0EF33D 8F590443` |
| FNV-1a 64 | `AA06D49581B42E6D` |
| Disassembly | instruction 119 remains `lt r6.z, r2.y, cb2[12].y`; instruction 120 becomes `if_nz l(0x3f800000)` |
| D3D validation | independently accepted by D3D11 WARP `CreatePixelShader`, HRESULT 0 |

GPFIX applies the patch only through the exact `CreatePixelShader` identity path, validates one shader chunk and one unique 11-word stock context, preserves byte length/token count, repairs the Microsoft DXBC checksum, post-validates the transformed sequence, registers the transformed identity, and retries stock bytecode if D3D shader creation fails. Separate attempt, accepted, and fallback counters are exposed in the GameDataReady log.

### Telemetry if A/B 1 is ambiguous

At the exact shader bind/draw, capture one bounded snapshot for controlled level and upward pitch poses:

- `b2`: 736 bytes, especially rows 0, 11, 12, 13..36, 37..39, 42, and 45;
- `b8`: 16 bytes;
- `b12`: at least 816 bytes, especially rows 0..2 and 32..47.

CPU-replay both-eye viewport corners at the cascade thresholds and report shadow UV minima/maxima and samples outside `[0,1]`. No per-frame file I/O, heap churn, or unbounded logging is acceptable.

### A/B 2: radial/distance fade

Only if the first A/B does not resolve the behavior, neutralize or delay the shared radial fade in a separate build. Do not combine it with the final-cascade patch; otherwise the headset result cannot identify which term mattered.

Implemented radial-only transformation at stock instructions 177 and 178:

```text
Stock:
add r0.w, r0.w, l(-1.0)
mad r0.w, r1.w, r0.w, l(1.0)

Diagnostic:
mul r0.w, r0.w, l(1.0)
mad r0.w, l(0.0), r0.w, r0.w
```

The incoming `r0.w` is the final cascade/split-blended PCF result. The diagnostic copies that finite value without the fractional round trip of `(shadow - 1) + 1`; it ignores only the computed radial confidence in `r1.w`, which is overwritten at instruction 180. Cascade selection, matrices, PCF, split blending, the VR-only cutoff, and all earlier radial calculations remain stock.

The complete unique 16-word stock suffix at file offset `0x5550` is replaced atomically. The generated artifact validates as:

| Property | Value |
|---|---|
| Size | 26,152 bytes, unchanged |
| DXBC checksum | `69A4A472 7376476C 88972952 43B475E1` |
| FNV-1a 64 | `9FB9B1987AC90943` |
| Disassembly | instruction 177 becomes `mul r0.w, r0.w, l(1.0)`; instruction 178 becomes `mad r0.w, l(0.0), r0.w, r0.w` |
| D3D validation | independently accepted by D3D11 WARP `CreatePixelShader`, HRESULT 0 |

Interpretation:

- movement/fade disappears or its boundary moves: the radial term is causal and needs a stable production replacement rather than permanent removal;
- behavior is unchanged: restore the radial term and capture live `b2`, `b8`, and `b12` state for both pitch poses, then CPU-replay per-eye cascade/atlas coverage;
- new distant shadow artifacts appear while the original moving boundary remains: the term is working as a distance policy but is not the cause of the reported pitch coupling.

### Producer correction only if coverage is proven deficient

If live replay proves that combined-frustum eye corners exit valid atlas coverage, correct the union before cascade bounds quantization/crop and preserve texel snapping. Do not hide missing coverage by sampler clamping or permanently expanding every bound without evidence; both reduce effective shadow resolution or create border artifacts.

## Sun-relative live capture

After the first two A/Bs produced no visible change, GPFIX removed the directional-shadow bytecode replacement entirely. Execution census then proved why those results were non-diagnostic: the patched 26,152-byte objects were created but never used for the visible pass. Those headset results therefore do **not** disprove either mechanism in the active shaders.

A dedicated exact-identity diagnostic is now keyed to the active 9,388-byte directional-light consumer (`2BF99E4AE72E5F31`). It captures 48 samples over approximately 24 seconds, beginning after a three-second arming delay. Each sample asynchronously copies the currently bound buffers/resources at that exact executing draw:

- `b2`: the complete 46-row directional-light buffer;
- `b8`: the one-row stereo selector buffer;
- `b12`: up to the complete 85-row native camera allocation, with a required 51-row shader-visible prefix;
- `t3`: scene depth description;
- `t5`: cascaded shadow-map array description;
- the active viewport set.

Sampling uses reusable `D3D11_USAGE_STAGING` buffers and `D3D11_MAP_FLAG_DO_NOT_WAIT`. The render callback performs no file I/O and never blocks waiting for the GPU. The process-lifetime reporter logs only after the bounded capture completes or fails. The reported `targetExecutions` value is incremented only from the exact-identity draw hook, so it proves draw execution rather than shader-creation acceptance. Logged rows are `b2[0,11,12,13..39,42,45]`, `b8[0]`, and `b12[0..2,32..47,59,60]`; the retained snapshot contains the full captured prefixes for offline replay.

The controlled pose sequence is: toward sun, away from sun, toward-sun pitch sweep, away-from-sun pitch sweep. The captured constants will show whether per-eye cascade coordinates or split eligibility cross a boundary only in the failing orientation.

## Runtime results

The first final-cutoff diagnostic was accepted for all three runtime-created 26,152-byte copies (`directionalShadowAttempts=3`, `directionalShadowAccepted=3`, `directionalShadowFallbacks=0`). In the controlled headset pitch sweep the visible movement/fade was unchanged.

The isolated radial-fade diagnostic was then accepted for the same three runtime-created copies with zero fallbacks. The controlled headset pitch sweep was again unchanged. During that run, the user established that the failure is sun-direction-relative: it occurs when looking toward the sun and does not occur when looking away.

The later execution census showed that none of those three patched objects executed. Both runtime results are therefore **INCONCLUSIVE**, not negative causal results. Both old bytecode diagnostics and their patch tooling remain removed. The deployed code uses stock directional-shadow bytecode and carries only the bounded capture retargeted to the exact active consumer described above.

### Active-consumer capture result

The retargeted run completed all 48 samples. The exact draw hook recorded 2,399 executions, proving that this is the live consumer rather than merely a created shader object. Every sample bound:

- viewport `5376 x 2880`;
- scene depth `5376 x 2880` at `t3`;
- shadow comparison map `8192 x 8192`, two array layers, at `t5`;
- complete `b2[46]`, `b8[1]`, and the 85-row native `b12` allocation.

The aggregate `valid=false` flag is caused only by stock NaNs in `b12[40..47]`, the unused sky/far inverse-projection rows for this ground-shadow replay. The normal receiver path uses finite `b12[32..39]`; all cascade matrices, thresholds, resources, and viewport state needed here were captured successfully.

CPU replay applied the shader's exact packed-eye reconstruction and per-eye final-cascade matrices to the bottom-center ray at the final cascade threshold. In the initial/failing orientation the representative coordinates remained comfortably inside the map, for example frame 0 produced left `(0.160, 0.853)` and right `(0.148, 0.800)`. After turning to the opposite orientation, the same ray approached or crossed the upper map edge, with multiple right-eye values slightly above `1.0`. Therefore simple light-space atlas under-coverage does not match the reported directionality: the observed disappearance occurs in the orientation with better bottom-center coverage.

This does not prove that every visible receiver is inside the map, because depth contents were not copied. It is sufficient to reject a blanket producer-expansion patch as the next move and to test the active VR-only cutoff first.

### Active final-cascade cutoff A/B

The next isolated diagnostic targets only the executing 9,388-byte shader (`2BF99E4AE72E5F31`). The unique stock cutoff sequence occurs once at file offset `0xE74`. The comparison at instruction 115 remains stock; instruction 116 changes only from `if_nz r6.z` to `if_nz l(0x3f800000)`.

Validated generated artifact:

| Property | Value |
|---|---|
| Size | 9,388 bytes, unchanged |
| DXBC checksum | bytes `119347DC3E29F035C554B9FB289752CC` |
| FNV-1a 64 | `0F30FA133209F512` |
| SHA-256 | `362515FA74CFA8C9A98F020751885C726B41968DD103AF2A0ED09DDC435EA687` |
| Modified payload offsets | `0xE98..0xE9F`; all other payload bytes stock |
| Disassembly | instruction 115 remains the stock comparison; instruction 116 is unconditional true |

The 3,248-byte active shadow-only consumer, cascade matrices, 3x3 PCF, split blending, radial fade, light-space atlas, and producer all remain stock. Runtime creation has exact attempt/accepted/fallback counters and retries the original bytecode if Direct3D rejects the diagnostic.

### Symptom reclassification and cleanup

The active-cutoff build did not change the reported composite visual. Subsequent headset isolation established that ordinary cast shadows themselves were stable: the changing pattern belonged to SAO and reflections on the same ground receivers. The active-cutoff result therefore cannot be treated as a shadow-only causal test.

GPFIX has restored stock directional-shadow bytecode and removed the active cutoff patch, bounded capture, counters, reporter, build verifiers, and patch tooling. No shadow shader is intercepted by the current testbed. Future work in this area requires a new independently reproducible shadow-only observation; the current runtime loop proceeds through SAO and SSLR instead.

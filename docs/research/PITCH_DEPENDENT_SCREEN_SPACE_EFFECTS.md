# FO4VR Pitch-Dependent Screen-Space Effects

**Status:** SSLR static root-cause split complete; raw SSLR isolation deployed  
**Observed behavior:** reflections are now matched between the eyes, but screen-space reflection content that remains on-screen still moves or changes with HMD rotation, especially across the horizon. The already-corrected cubemap stereo defect is separate. Off-screen information loss is explicitly not the target.

## Verdict

FO4VR SSLR has three separate horizon/periphery failure mechanisms:

1. The prepass hard-rejects a reflection unless `reflected.z > 0.2`. Because `reflected` is in view space, the gate rotates with the HMD and can reject an otherwise in-screen ray solely because head pitch crosses the threshold.
2. Rays that pass the angular gate use a projected far point and divide by `delta.z`; the construction becomes unstable as the projected ray approaches the view-plane/horizon singularity.
3. The raytrace stage applies a fixed screen-space ray-length fade equivalent to `max(1 - 2 * length(startUV - hitUV), 0)`. It reaches zero at distance `0.5` even if both positions are still inside the same eye viewport.

GPFIX already fixes a fourth, separate problem: stock raytrace radial fading was centered on the full packed stereo atlas. The current patch calculates it about each eye-local center and rejects hits that cross the internal eye boundary. The reflection-composite/cubemap correction also removed the dominant between-eye mismatch; neither correction removes the three current-view SSLR mechanisms above.

## Blind-audit verdicts

| Candidate | Supporting evidence | Counterpoint / limit | Verdict |
|---|---|---|---|
| A view-space angular threshold changes valid in-screen rays with pitch | Exact stock instruction compares reflected view-space z with `CB0[1].y`; producer maps it to `fSSLRAngleThreshold=0.2` | A negative z rejection is necessary for genuinely behind-camera rays | CONFIRMED premature cutoff for `0 < z <= 0.2` |
| Endpoint projection is unstable at the horizon | Far point is projected, then endpoint uses `delta.xy / delta.z` | The stock threshold may hide most singular cases | CONFIRMED arithmetic risk; runtime visual contribution still needs isolated proof |
| Fixed ray-length fade can erase an in-screen hit | Terminal weight is zero when eye-local UV distance is at least 0.5 | Long rays are less reliable and some confidence falloff is reasonable | CONFIRMED policy limitation; exact replacement curve remains a design decision |
| Packed-atlas radial fade caused the current horizon defect | It was wrong in stock and is already corrected by GPFIX | User still observes pitch-dependent behavior after that correction | DISPUTE as the remaining sole cause |
| Only unavoidable off-screen source loss explains the behavior | SSR cannot reconstruct data genuinely outside the current view | User reports relevant data remains on-screen; the shader contains earlier in-screen rejection/fade | DISPUTE as a complete explanation |
| Temporal reprojection is the primary source | No evidence from the prepass or raytrace root terms | Current defect follows explicit current-view math | DISFAVORED for this phase |

## Exact prepass identity

Authoritative stock capture:

`F:\fo4dev\PROJECT_ROCK_V2\Docs\FO4VR_STEREO_VISUALS_RESEARCH\evidence\focus_shadow_shaders\extracted\shader_3772_PS_0x00d5f2b0.dxbc`

| Property | Value |
|---|---|
| Stage/model | pixel, `ps_5_0` |
| Size | 3,080 bytes |
| FNV-1a 64 | `BB9FDCC3817DC31C` |
| DXBC checksum | `ACB92B5F CC72D1AF 2E08AF26 715E3A04` |
| GPFIX source reconstruction | `shaders/SslrPrepassPS.hlsl` |

The exact stock instructions include:

```text
lt r0.w, cb0[1].y, r2.z
if_nz r0.w
...
mad r2.xyz, r2.xyzx, l(1000,1000,1000,0), r1.zwyz
```

The reconstructed flow is:

```hlsl
float3 reflected = reflect(-viewDirection, normal);

if (reflected.z > SslrParams[1].y) {
    float3 farPoint = viewPosition + reflected * 1000.0;
    float3 projectedFarPoint = ProjectForEye(farPoint);
    float3 delta = projectedFarPoint - projectedStart;
    endpoint.xy = projectedStart.xy
        - projectedDepth * delta.xy / delta.z;
}
```

Therefore the two consecutive horizon-sensitive cases are:

```text
reflected.z <= 0.2
    -> immediate hard rejection

reflected.z > 0.2 but projected delta.z approaches zero
    -> unstable or extremely long projected endpoint
```

That supports the user-visible sequence in which a reflection can move/stretch and then abruptly fade or disappear as pitch changes.

## Exact parameter producer

FO4VR native producer:

| Item | VA | RVA | Verified behavior |
|---|---:|---:|---|
| `BSImagespaceShaderSSLRPrepass::vfunction5` | `0x1427DEDC0` | `0x027DEDC0` | Reads SSLR settings and populates prepass constants |
| SSLR settings accessor | `0x1427AEEB0` | `0x027AEEB0` | Returns the settings owner used by the producer |
| `BSImagespaceShaderSSLRRaytracing::vfunction5` | `0x1427DF2B0` | `0x027DF2B0` | Populates raytrace constants |

Relevant settings-owner layout:

| Offset | Setting | Stock default |
|---:|---|---:|
| `+0x124` | `fSSLRIntensity:SSLR` | 1.00 |
| `+0x128` | `fSSLRBlendingPower:SSLR` | 0.20 |
| `+0x12C` | `fSSLRAngleThreshold:SSLR` | 0.20 |
| `+0x130` | `fSSLREdgeFadeFactor:SSLR` | 10.0 |

The executable setting record for `fSSLRAngleThreshold:SSLR` contains bytes `CD CC 4C 3E`, the IEEE-754 value `0.2`. Producer mapping establishes `CB0[1].y` as that setting.

Other embedded defaults:

| Setting | Value |
|---|---:|
| `fSSLRVerticalBlurPower:SSLR` | 2.00 |
| `fSSLRVerticalAlignmentPower:SSLR` | 1.00 |
| `fSSLRVerticalStretchingPower:SSLR` | 5.00 |
| `fSSLRRayStepScale:SSLR` | 0.22 |

## Exact raytrace identity and terminal fades

Stock raytrace identity currently accepted by GPFIX:

| Property | Value |
|---|---|
| Size | 68,624 bytes |
| FNV-1a 64 | `E4DB1ED97A719E55` |
| DXBC checksum | `6DF2B232 8530B38C 3A519509 AEEE0713` |
| Current patched artifact | `build-fast/sslr_raytrace_patched.dxbc` |

The terminal weighting retains a fixed ray-length fade equivalent to:

```hlsl
float rayDistance = length(startUV - hitUV);
float distanceFade = max(1.0 - 2.0 * rayDistance, 0.0);
```

It also applies eye-local radial/periphery fade, depth-tolerance fade, and multiplication/squaring of the combined terminal alpha. The distance term can suppress a hit before it reaches a viewport boundary.

## What is unavoidable

- Specular reflections are view-dependent, so physically correct reflection coordinates move with the observer.
- An on-screen object is not automatically a valid SSR hit. The reflected ray must intersect its current-eye depth representation along the screen-space path.
- A ray that genuinely passes behind the camera or leaves the eye viewport lacks current-frame screen-space data. Filling that case requires history, reflection probes/cubemaps, planar captures, or ray tracing.

The defects above are earlier than those unavoidable limits: positive-z rays are rejected at 0.2, in-screen paths can fade to zero at fixed distance 0.5, and far-point projection becomes singular before robust clipping determines validity.

## Isolated runtime experiments

### A/B 1: angular-gate diagnosis

Change only the current replacement prepass gate:

```hlsl
// Stock-equivalent
if (reflected.z > SslrParams[1].y)

// First diagnostic candidate
if (reflected.z > 0.05f)
```

Do not treat this as the production fix.

- If disappearance occurs later in the same pitch sweep, the stock 0.2 gate is directly implicated.
- If movement/stretching then becomes more violent near the later boundary, the underlying projection singularity is simultaneously exposed.
- If the boundary is unchanged, isolate terminal raytrace fades next.

### Production correction: clipped reflected segment

1. Build the reflected segment in view or homogeneous clip space.
2. Clip it against the front/near plane and the same-eye frustum.
3. Reject only when no valid in-front segment remains.
4. Project the clipped endpoint.
5. Supply a bounded, physically valid ray to the marcher.
6. Keep only a true degeneracy epsilon guard.

A blind clamp of `delta.z` is not correct: it changes ray direction/length and can select the wrong geometry. Allowing a behind-camera far point to project through the camera can mirror the endpoint and create false hits.

Integration constraint: the raytrace stage pairs endpoint XY with its endpoint-depth representation. If clipping moves the endpoint along the 3D ray, the associated depth must remain consistent. If the two current render targets cannot express the required clipped contract, the prepass and raytrace replacements need a coordinated format/meaning change.

### A/B 2: fixed ray-length fade

Only after prepass geometry is stable, change the fixed distance fade independently. Compare:

- a later fixed fade; and
- a confidence fade derived from distance to the same-eye viewport boundary.

Keep radial fade, depth tolerance, hit validity, marcher steps, and eye-boundary rejection unchanged. This distinguishes prepass construction failure, premature terminal suppression, and genuine missing screen-space data.

## Relationship to regular directional shadows

The latest headset isolation reports that ordinary directional shadows remain stable while AO and reflections change. The previously documented VR-only directional-shadow cutoff still exists in shader code, but it is not evidence that regular shadows cause the currently observed moving pattern. SSLR contains its own view-space angular gate, projection singularity, and terminal ray-length policy and must be tested independently.

## Runtime results

### 2026-08-20: raw SSLR world

GPFIX now selects the raw SSLR output for all four exact live DFComposite permutations. The diagnostic keeps the corrected packed-eye prepass, eye-isolated blur, raytrace eye-boundary rejection, and eye-local radial fade. It removes cubemap color, SSLR validity blending, and final material modulation from the displayed result.

The surface-anchored cubemap correction remains in the source and stays available as the normal composite mode. It does not affect the active raw SSLR diagnostic output.

Expected headset result:

- surfaces with no SSLR data are black;
- visible color is the stock-scaled SSLR buffer;
- cubemap fallback cannot hide an SSLR loss or movement;
- head-pitch and head-yaw changes can be attributed to the SSLR path before final composition.

### 2026-08-20: angular-gate A/B

The raw SSLR world now uses `reflected.z > 0.05` instead of the stock dynamic threshold, which is `0.2` in the current game configuration. This candidate changes only the prepass acceptance gate. It keeps the stock `1000`-unit projected endpoint, the generated endpoint-depth contract, the 32-step ray marcher, terminal fades, stereo seam rejection, and raw composite output.

Interpretation:

- if the movement or disappearance starts later in the same head sweep, the view-space gate is causal;
- if a larger moving or stretching region becomes visible near the later boundary, the hidden projection singularity is also causal;
- if the raw SSLR result does not change, test the fixed ray-length fade next.

Runtime result: no visible change. `GPFIX.log` confirmed that the 4,156-byte diagnostic prepass was accepted, the raytrace replacement was accepted, and all four raw reflection composites were accepted with zero fallback. The angular gate is not the primary cause of the whole reflection field moving with HMD rotation.

### 2026-08-20: coordinated view-space ray

The active prepass and raytrace contract no longer uses a projected 2D endpoint. The prepass keeps the decoded material normal and verified view/inverse-view transforms, computes the reflected direction in the selected eye's view space, and stores that direction through signed octahedral encoding in the existing two-channel prepass target.

The matching raytrace shader:

- reads the reflected direction from the existing `t1` target;
- reconstructs the receiver from native full-resolution depth and the selected eye's inverse projection in `b12`;
- advances 32 samples along the reflected ray in view space;
- projects every sample through the matching eye projection;
- rejects any sample outside that eye or across the packed stereo seam;
- reconstructs scene geometry from depth and refines the first view-depth crossing five times;
- preserves the existing source color, output, blur, and raw-composite resource slots.

This removes the head-relative 2D endpoint and its projected DDA approximation as the reflection source of truth. The material normal detail remains active; no geometric-normal substitution was used.

Runtime result: the raw SSLR diagnostic became completely black. The fresh runtime log confirmed that the 3,948-byte prepass and 10,304-byte raytrace replacements both executed, and that all four raw reflection-composite replacements executed, with zero stock fallback. This is a replacement-shader output failure rather than a creation, deployment, classification, or composite-selection failure.

The exact raytrace draw capture found `b0` present at 48 bytes and `b12` present at 1,360 bytes. This rules out a missing camera binding. The capture was removed after recording the result.

The black output was instead caused by a depth-contract error in the first view-space replacement. Raytrace `t0` is already linear view depth: the stock ray marcher compares values loaded from `t0` directly with its reconstructed linear ray depth. The replacement incorrectly treated `t0` as projected hardware depth and inverse-projected it again. The corrected shader now uses the prepass `t2` value as receiver view depth, uses raytrace `t0` as scene view depth, reconstructs only the selected eye's camera ray from `b12`, and scales that ray to the supplied linear depth. This keeps ray position, scene position, and intersection gaps in one eye-local linear view space.

Runtime result: raw reflections returned. Horizontal behavior is reported as nearly perfect. A remaining defect affects either pitch motion at the left/right periphery or vertical/side-facing surfaces; that distinction is pending explicit headset clarification because the two cases have different owners. The first case implicates eye-local Y reconstruction/projection or sampling at peripheral rays. The second implicates the reflected normal, geometric discontinuities, or material-normal filtering on vertical surfaces.

Clarification: both cases are visible, but the dominant defect is on walls while turning the HMD left and right. This pattern is consistent with filtering the two-channel reflected direction rather than failure of the linear view-space trace. Ground reflections usually remain in the front octahedral hemisphere. Wall reflections can cross the signed octahedral fold during yaw. Linear interpolation of values across that fold does not interpolate the represented 3D direction and can decode into an opposing or unstable direction.

The next isolated candidate loads the direction and matching receiver view depth from the exact prepass pixel. It removes `s1`/`s2` filtering from those encoded/intersection inputs while retaining linear sampling only for final reflected scene color. Material-normal detail, ray construction, 32-step march, depth crossing, refinement, eye isolation, and raw composite output remain unchanged.

Runtime result: no material improvement. Reflections remain focused around the current screen center and change increasingly as the reflected source is farther from that center. Horizontal surfaces also show the behavior when tested across more locations. Raw octahedral filtering is therefore not the primary owner of the remaining defect.

The dominant remaining behavior is pure current-view ownership. The same world-space reflected ray has less traceable color/depth support as its projected path approaches the selected eye's image boundary. Far reflection sources amplify small angular changes and cross the current frustum sooner. This cannot be made orientation-independent while the only radiance source is the current eye image.

The next test changes radiance ownership rather than further changing the screen ray. GPFIX retains current view-space SSLR for high-confidence local hits and adds a shared world-direction radiance/validity history built from both eyes. Long, peripheral, or missing rays move toward that world-anchored source. The raw DFComposite diagnostic continues to exclude vanilla cubemaps so the headset result can be attributed to current SSLR versus GPFIX history without stock fallback hiding either source.

# FO4VR Peripheral Horizon Distance Research

**Status:** root mechanism identified; no horizon code change  
**Binary preflight:** `ghidra_fo4vr` resolved independently known function `0x1429126C0` in the authoritative FO4VR image  
**Observation:** at a fixed player position, horizon content such as mountains and ocean/water has a shorter effective visible distance near forward view center and reveals more as the same direction moves toward an eye's periphery during head rotation.

## Result

FO4VR uses a conventional finite perspective far plane at approximately `50,000` game units. That plane is flat and perpendicular to camera forward; it is not a sphere centered on the player. A fixed world point at radial distance `D` has camera-forward depth:

```text
z_view = D * cos(theta)
```

and survives the far plane while:

```text
D * cos(theta) <= F
```

where `F` is the finite far distance and `theta` is the point's angle from camera forward. A point farther than `F` can therefore be clipped at view center and become visible after head rotation moves it far enough into the periphery. The boundary is attached to the HMD orientation because `theta` is defined by the current camera-forward vector.

This is the reported direction exactly. It does not require an eye mismatch, cubemap defect, temporal history, or changing player position.

## Candidate mechanisms

| Candidate | Why it fits | Required disproof/proof | Verdict |
|---|---|---|---|
| Planar far clip / camera-forward depth limit | A perspective far plane at constant view `z` reaches farther radially along oblique rays by `1/cos(theta)` | Live stereo projection decodes to near `1`, far approximately `50,000`; the native matrix builder is finite and the CPU-frustum builder independently uses six flat planes | **CONFIRMED; primary cause** |
| Fog/fade uses view-space `z` | The same receiver has smaller forward depth at larger view angle and would be less fogged/faded | Exact stock fog-enabled water permutations compute `sqrt(dot(P,P))`, not `P.z`; stock landscape material passes do not own the final horizon clip | **DISPUTE for water; not needed to explain terrain** |
| Terrain/water LOD uses view-space `z` | Peripheral receiver can be classified as nearer without player movement | Generic `BSFadeNode::CheckFadeRadius` uses Euclidean distance; active terrain load distances merely ensure geometry exists behind the 50k central plane | **DISFAVORED as primary cause** |
| Combined/per-eye frustum mismatch | Wide combined VR culling can admit content outside the central eye direction | `NiCamera` owns an explicit extra combined frustum and CPU culling constructs the normal six planes from it; the same planar far geometry is already sufficient | **DISFAVORED; no mismatch required** |
| Occlusion/history latency | Head rotation exposes previously untested regions and conservative systems may reveal them late | Cannot explain the exact angle-distance law shared by large terrain and water, and no translation is required | **DISFAVORED** |
| Lens/compositor distortion | Peripheral display samples correspond to a wider optical angle than naive projection | The HMD's wide asymmetric tangents magnify the flat-plane behavior, but the submitted engine projection itself contains the finite far plane | **PARTIAL enabling factor, not root cause** |

## Verified live projection

The retained runtime stereo snapshot in `FO4VRGodrays.log` records these exact per-eye projection rows:

```text
eye 0:
[[ 0.93007326, 0,          0,       0 ],
 [ 0,          0.86867154, 0,       0 ],
 [ 0.06992678, 0.035242487,1.00002, 1 ],
 [ 0,          0,         -1.00002, 0 ]]

eye 1:
[[ 0.93007326, 0,          0,       0 ],
 [ 0,          0.86867154, 0,       0 ],
 [-0.06992678, 0.035242487,1.00002, 1 ],
 [ 0,          0,         -1.00002, 0 ]]
```

For the engine's conventional row-vector D3D perspective form:

```text
m22 = F / (F - N)
m32 = -(N * F) / (F - N)
```

the logged values decode to `N = 1` and `F` approximately `50,000`. `1.00002` is the log-rounded value of `50000 / 49999`.

The asymmetric FOV terms decode to the following eye-local tangents:

| Ray boundary | Tangent magnitude | Approximate angle |
|---|---:|---:|
| inner horizontal | `1.000000` | `45 degrees` |
| outer horizontal | `1.150368` | `49 degrees` |
| top | `1.110613` | `48 degrees` |
| bottom | `1.191754` | `50 degrees` |

For a conventional perspective projection with far plane `z_view = F`, a ray at angle `theta` from camera forward intersects that plane at radial distance:

```text
R(theta) = F / cos(theta)
```

Using the live eye tangents directly:

| Location inside one eye | Radial multiplier relative to center | Approximate reach with `F=50,000` |
|---|---:|---:|
| center | `1.000000` | `50,000` |
| inner horizontal edge | `1.414214` | `70,711` |
| outer horizontal edge | `1.524253` | `76,213` |
| outer-bottom corner | `1.934845` | `96,742` |

The corner ray is approximately `58.88 degrees` from camera forward. Thus FO4VR's current eye projection can display almost twice the radial world distance at its widest corner as it can at the center, even though every pixel shares the same nominal far-plane value.

Example: an LOD mountain `70,000` units away is clipped while centered because its forward depth is `70,000`. It becomes eligible once it is more than `acos(50,000 / 70,000) = 44.4 degrees` away from camera forward—almost exactly where the outer eye begins.

## Native camera and culling proof

### Projection construction

`0x14286F350` passes a seven-float frustum record to `0x141DA8E60`. The latter constructs the normal D3D finite perspective matrix:

- reciprocal left/right and top/bottom extents;
- `far / (far - near)` in the depth row;
- `-(near * far) / (far - near)` in the translation row;
- homogeneous `w = z`.

There is no infinite-far or spherical depth mapping in this path. The local OpenVR header explicitly exposes `GetProjectionRaw` for applications that want to build an infinite-Z projection, but the live FO4VR matrix proves the game chose a finite one.

### VR `NiCamera` layout

The constructor at `0x141C2BAD0` independently proves that a stereo camera owns:

- a dynamic-array pointer at camera `+0x1A0` holding `count + 1` frustum records of `0x1C` bytes;
- eye-specific arrays for `count` eyes;
- the original eye count at `+0x208`;
- a pointer at `+0x200` to the extra combined/cyclopean frustum record.

The FO4VR-mapped `NiCamera::SetViewFrustum` at `0x141C2BFA0` iterates the dynamic frustum-record array and copies the incoming near/far fields to record `+0x10/+0x14`. It is an independent witness for the seven-float record contract. It does not, by itself, prove that every live main-camera update reaches this public setter rather than a VR-specific direct producer.

This is not the flat/CommonLib `NiCamera + 0x160` layout; using that flat layout for a FO4VR fix would be wrong.

### CPU frustum culling

`BoundInFrustum` at `0x1401D7760` caches six planes built by `0x141C2AC30 -> 0x141C2AC50`. The builder consumes the camera's combined frustum at `camera + 0x200`, constructs explicit near and far planes from frustum fields `+0x10/+0x14`, and constructs four side planes from the left/right/top/bottom tangents. Bound tests then evaluate a sphere against all six planes.

CPU admission therefore uses the same *shape* of flat far-plane geometry and can have the same angular bias. GPU homogeneous clipping independently enforces the verified approximately-50k projection plane and is sufficient to create the symptom even if CPU culling is more conservative. The exact live numeric far value of the combined `+0x200` record has not yet been captured; it must be logged before implementation rather than assumed to equal the GPU far value.

## Why mountains and ocean are available to reveal

The active MO2 profile is `D:\FO4\profiles\Test`. Its terrain settings include:

| Setting | Active value |
|---|---:|
| `fBlockMaximumDistance` | `161232` |
| `fBlockLevel2Distance` | `83232` |
| `fBlockLevel1Distance` | `27876` |
| `fBlockLevel0Distance` | `14336` |
| `fTreeLoadDistance` | `25000` |
| `fSkyCellRefFadeDistance` | `150000` |
| `fMeshLODLevel1FadeDist` | `9999999` |
| `fMeshLODLevel2FadeDist` | `9999999` |

The terrain manager may keep blocks out to `161,232`, far beyond the central projection limit. A large water plane also extends beyond the camera's central far plane. The projection/culling plane can therefore expose real already-available terrain and water between roughly `50k` and `76k` at the horizontal periphery, and up to roughly `97k` toward the widest corner.

These settings enable the symptom; increasing them further cannot make a flat 50k central plane spherical.

## Fog and ordinary LOD counterchecks

### Exact stock water shaders

The `VerifiedWaterLinearLighting` assets are byte-for-byte originals extracted from `Shaders012_VR.fxp`, not generated replacements. In every fog-enabled original water permutation, the distance operand is radial:

```text
dp3 distanceSquared, viewPosition.xyz, viewPosition.xyz
sqrt distance, distanceSquared
mad  fogCoordinate, distance, cb12[71].x, -cb12[71].z
```

For example, `WaterColor_00000000.dxbc` is 6,752 bytes with SHA-256 `5C13CE90602002EF367AE8DBF7AC552B43560D47508A9CDA6A8E433685A75C80`, and uses `v5.xyz` exactly as shown. Other feature permutations use `v3`, `v5`, or `v6`, but every permutation that consumes `cb12[71]` first performs `sqrt(dot(P,P))`.

Water atmospheric distance fog is consequently rotation-invariant for a fixed world point. It cannot be the source of the ocean becoming less fogged merely because it moved laterally in the eye. The water geometry is still subject to the finite projection far plane before its pixel shader runs.

### Landscape material pass

The exact stock `LandscapeLod*` pixel shaders in `VerifiedLinearLighting` write deferred material/G-buffer outputs. They do not own a view-depth horizon clip that could restore pixels rejected by the vertex projection. Later lighting or atmosphere can color surviving landscape pixels, but cannot recover geometry beyond the finite homogeneous far plane.

### Generic fade radius

`BSFadeNode::CheckFadeRadius` at `0x1427A9090` subtracts camera position from node position and evaluates:

```text
sqrt(dx*dx + dy*dy + dz*dz)
```

before applying the node's fade thresholds. That generic object/LOD fade is radial and does not change when only camera orientation changes. Terrain has additional streaming/LOD policy, but a separate view-depth LOD bug is unnecessary to explain the verified far-plane behavior.

## Counterpoints and limits

- A conventional flat far plane is normal perspective-rendering math. The defect is its visible use as a world-distance horizon in a very wide-FOV headset, where the radial error becomes large.
- The HMD/compositor did not invent the 50k depth cap. Its asymmetric projection tangents make the flat-plane geometry much more noticeable than on a narrow flat display.
- A large bound can straddle the far plane and remain admitted while its vertices are clipped. CPU culling and GPU clipping will not always pop on the exact same frame, but both have the same angular bias.
- Weather, height fog, and atmosphere can soften or hide the boundary. They may change how obvious it is, but exact stock water distance fog is radial and cannot reverse the geometric result.
- This audit does not claim every FO4VR LOD decision is radial. It establishes that the finite planar camera boundary alone is both present and sufficient, while the two strongest competing distance-fade paths inspected are radial.

## Quality-preserving correction strategy

### Smallest decisive GPFIX A/B

The first diagnostic should change only the world camera's finite far distance while keeping the HMD tangents, near plane, transforms, resolution, shaders, and player position unchanged:

1. first capture the live per-eye and combined-frustum far fields and identify their complete producer;
2. raise the world-camera projection far distance from approximately `50,000` to approximately `100,000`, and update the combined CPU frustum consistently if its live far plane would otherwise remain closer;
3. let the engine rebuild both projection matrices and all six CPU frustum planes from the synchronized values;
4. log the decoded GPU near/far and combined-frustum far after the update;
5. compare the same fixed mountain/ocean while moving it between center and periphery.

Predicted result: the former peripheral content becomes visible near center and the angular reveal boundary moves much farther outward. If that does not happen, a second mechanism is masking the projection change.

Changing only GPU matrix bytes is not an acceptable production fix because CPU culling would retain the old 50k plane. Changing only the CPU frustum is equally incomplete because hardware clipping would still reject the pixels.

### Production invariant

The final result should use a constant radial horizon, not reduce the current peripheral range. A fidelity-preserving design is:

- choose a radial world horizon at least as large as the current maximum useful peripheral reach (approximately `97k` for this live projection, subject to scene/performance qualification);
- use a finite projection far enough, or a carefully integrated infinite-far projection, that the radial horizon is never cut first by the flat hardware plane;
- preserve radial distance for terrain/distant-object admission and fog/fade;
- verify water, landscape LOD, distant objects, sky/atmosphere, depth reconstruction, SAO, SSLR, shadows, TAA, and volumetrics against the changed projection contract;
- retain exact eye-local tangents and stereo transforms.

Shrinking peripheral visibility down to the current 50k center would also make the horizon more uniform, but it would delete visible world detail and violates the project's no-fidelity-loss requirement.

An infinite-Z projection is architecturally possible—the local OpenVR interface explicitly anticipates it—but is not the first experiment. FO4VR's CPU frustum, depth reconstruction, post effects, and LOD/fog inputs currently assume a finite far value and must be audited together before such a conversion.

## Evidence ledger

| Claim | Raw witness | Verdict |
|---|---|---|
| Live per-eye projection is finite with near `1`, far approximately `50,000` | `FO4VRGodrays.log`, `GFSDK ViewerDesc eye 0/1 [PostLoadGame]` | CONFIRMED |
| Per-eye outer horizontal tangent is `1.150368` and lower tangent is `1.191754` | Same live matrices; direct projection inversion | CONFIRMED |
| Outer horizontal radial reach is `1.524253F`; outer-bottom reach is `1.934845F` | Direct Euclidean length at `z=F` | CONFIRMED |
| Native renderer constructs normal finite perspective depth | `0x14286F350 -> 0x141DA8E60` | CONFIRMED |
| Stereo `NiCamera` owns a separate combined frustum at `+0x200` | constructor `0x141C2BAD0` | CONFIRMED |
| CPU bound culling uses six planes including planar near/far | `0x1401D7760`, `0x141C2AC30`, `0x141C2AC50`; exact live combined far value remains uncaptured | CONFIRMED shape; numeric value OPEN |
| Terrain is kept available well beyond 50k | active MO2 profile terrain distances | CONFIRMED |
| Stock water distance fog is radial | exact `VerifiedWaterLinearLighting` DXBC permutations | CONFIRMED |
| Generic fade-node distance is radial | `BSFadeNode::CheckFadeRadius` at `0x1427A9090` | CONFIRMED |
| Temporal history or compositor mismatch is required | no; verified geometry is sufficient | DISPUTE |

## Implemented GPFIX diagnostic — 2026-08-15

The authorized synchronized A/B is implemented in the GPFIX testbed. The
complete world-camera producer was recovered before editing:

- `0x142804A90` receives `(NiCamera*, FOV scale, far, near)`; the far value is
  passed in `XMM2` and near in `XMM3`;
- the verified main-world caller at `0x1428415E4..0x142841602` loads the camera
  pointer from RVA `0x06885C80`, near from `0x06885CA8`, far from
  `0x06885CAC`, and calls that producer;
- the producer writes every eye-local frustum through `0x141C2BF60`, writes
  the union/combined record through `0x141C2BF80`, then publishes the camera
  update through `0x141C22FB0`;
- the frustum record is 0x1C bytes, with near at `+0x10`, far at `+0x14`, the
  eye array at camera `+0x1A0`, eye count at `+0x208`, and combined record at
  camera `+0x200`.

GPFIX hooks only `0x142804A90`, verifies the exact 1.2.72 prologue and all four
main-caller RIP/call relationships before installing, then requires both the
live camera pointer and the stock approximately-50k input range on every
application. Enabled mode substitutes `100000` only in the far argument
before the original producer runs. Shadow, UI, scope, reflection, and other
camera calls pass through without modification. Disabled mode is byte-for-byte
stock argument flow.

Hot A/B control is transactional through `GPFIX.ini`:

```ini
[WorldCamera]
bExtendedFarPlane=1
```

Saving `0` or `1` is observed by the existing 250 ms controller. Runtime
telemetry logs input near/far, selected far, both eye records, the combined
record, and the resulting finite projection depth coefficients at each mode
transition. The default is enabled even when an older existing INI does not
yet contain the new section.

Build-time regression validates the exact addresses, prologue identity,
main-camera-only predicate, atomic hot control, synchronized original call,
and MinHook ownership order. The capped `custom-fast` Release build,
auto-deployment, and both current test executables passed. Headset behavior is
still pending the user A/B.

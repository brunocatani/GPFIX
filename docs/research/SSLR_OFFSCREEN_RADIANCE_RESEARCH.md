# FO4VR SSLR Off-Screen Radiance Research

**Status:** architecture split complete; no off-screen implementation selected  
**Current test state:** raw SSLR isolation; cubemap fallback is intentionally excluded

## Short verdict

Current-frame screen-space reflections cannot retain a source after that source leaves the selected eye's color and depth buffers. A coordinate clamp, mirrored UV, or edge sample would return unrelated pixels and create false reflections. This limit can be covered, but not by SSLR alone.

The smallest production path is the existing hybrid: corrected eye-local SSLR for valid on-screen hits and corrected surface-anchored cubemaps for missing rays. This supplies stable off-screen environment reflections, but it cannot preserve dynamic objects that were visible a moment ago.

The smallest extension that can preserve recently visible dynamic reflection sources is stereo temporal radiance history. True off-screen lighting and global illumination require a world-space radiance source, such as dynamic probes or a DDGI-style cache. That is a new rendering subsystem rather than an SSLR shader correction.

## What the active raw diagnostic proves

The current raw reflection-composite mode displays only the SSLR result. It intentionally removes:

- cubemap color;
- cubemap fallback on invalid SSLR rays;
- final material modulation;
- validity blending that can hide missing screen-space data.

Therefore, a reflection disappearing when its source leaves the eye view is expected in this diagnostic. It does not mean the corrected cubemap path was lost. The normal composite path already has a source for rays that current-frame SSLR cannot resolve.

## Candidate sources

| Source | Can cover off-screen data | Dynamic objects | Stereo stability | Main limit |
|---|---:|---:|---:|---|
| Corrected static cubemaps | Yes | No | Already corrected | Probe age and local parallax |
| Per-eye temporal screen history | Recently visible only | Yes | Requires strict per-eye reprojection | Disocclusion, stale data, ghosting |
| World-space temporal surfel/radiance cache | Recently sampled world regions | Yes | Naturally shared if world-anchored | Larger implementation and leak control |
| Wider guard-band scene render | Yes, within added field of view | Yes | Must render both eyes independently | Additional geometry and shading cost |
| Dynamic player-centered cubemap | Yes | Yes, at capture time | Shared world source | Six views, update latency, parallax error |
| Local reflection/irradiance probe grid | Yes | Yes, after updates | Shared world source | Memory, update cost, visibility leaks |
| Hardware ray tracing | Yes | Yes | Requires a complete stereo renderer path | Not available through the current D3D11 FO4VR pipeline |

## Rejected shortcuts

### Clamp the ray to the screen edge

This samples the last visible pixel, not the point reached by the reflection ray. It produces stretched edge colors and head-locked smearing.

### Wrap or mirror UV coordinates

The opposite side of the render target is unrelated scene data. In a packed stereo target, wrapping can also read the other eye.

### Reuse one eye for the other eye

This reintroduces the stereo mismatch already corrected in the current work. Occlusion and parallax differ between eyes.

### Keep the last screen pixel without reprojection

The data remains attached to old screen coordinates. It moves with the HMD and creates exactly the head-relative behavior being removed.

## Temporal-radiance extension

A bounded GPFIX experiment can preserve reflection sources that were visible in recent frames:

1. Keep private reflection-color, linear-depth, normal, and confidence history for each eye.
2. Reproject history with the matching eye's previous and current camera matrices.
3. Reject history when depth, normal, eye ownership, or world-position agreement fails.
4. Clamp retained radiance against a current-frame neighborhood to limit stale bright pixels.
5. Decay confidence by time, disocclusion, motion, and distance from current valid samples.
6. Use history only when the current view-space ray has no valid hit.
7. Fall back to the corrected cubemap when both current SSLR and validated history fail.

This can preserve a bright object while it moves slightly outside the eye view after the user saw it. It cannot reveal an object that has never entered either eye's captured history. Fast head turns, doors, moving actors, and lighting changes require aggressive rejection to prevent ghost reflections.

The current GPFIX replacement boundary does not own private history textures or an extra shader-resource slot. Adding them requires explicit D3D11 resource lifetime, device-reset handling, one allocation per required eye/history surface, draw-scoped binding and restoration, and no per-frame allocation. It must not reuse unrelated resources that happen to remain bound at unused stock slots.

## Guard-band render

A wider color/depth render provides correct current-frame samples beyond the visible eye rectangle. It is the most direct answer for near-off-screen reflection rays, but it cannot be implemented by enlarging UV limits in the SSLR shader.

The engine must render geometry with a wider per-eye projection and matching culling frustum into larger private targets. The visible eye is then a crop of that render. This increases geometry, material, shadow, and bandwidth cost for both eyes. It also touches camera, culling, temporal, post-process, and compositor contracts. It is not a safe first GPFIX experiment.

## Dynamic probes and global illumination

Global illumination needs incident radiance from many directions at many world positions. A specular screen ray that returns one scene-color pixel is not enough to produce stable diffuse light bleed.

A practical D3D11-era route is a world-space probe cache around the player:

- maintain a sparse or scrolling 3D grid of irradiance/radiance probes;
- update only a bounded subset each frame;
- store directional radiance and visibility or distance moments;
- sample probes for diffuse bounce and rough-specular fallback;
- relocate or invalidate probes near geometry and after cell transitions;
- keep direct lighting separate so bounced light is not counted twice.

If probe updates use only current screen samples, this remains screen-derived GI and inherits incomplete visibility. A dynamic cubemap or explicit scene capture can feed off-screen directions, but adds render cost. A full DDGI-quality result also needs visibility tests to stop bright radiance from leaking through walls.

## Recommended sequence

1. Finish the remaining vertical/periphery correctness defect in current-frame SSLR.
2. Return from raw isolation to the normal hybrid composite and verify current SSLR plus corrected cubemap fallback.
3. Add a bounded, per-eye temporal-radiance prototype only if preserving recently visible dynamic sources is the next goal.
4. Measure rejection quality, ghosting, GPU cost, and memory before enabling it outside GPFIX.
5. Treat diffuse light bleed and GI as a separate world-space radiance-cache project. Do not overload the SSLR hit buffer with diffuse-GI ownership.

## Existing Community Shaders authority

Local Community Shaders already contains a more suitable world-direction history system than per-eye screen history:

- `package/Shaders/Community/IBL/UpdateEnvironmentCS.hlsl` projects both FO4VR eyes into one shared world-space cube;
- it uses verified current per-eye world-to-clip rows `b12[63..70]`;
- it stores a separate directional validity cube;
- directions outside both current frusta retain bounded history;
- `IblEnvironmentProvider` owns transactional front/back `R11G11B10_FLOAT` radiance and `R32_FLOAT` validity cube chains;
- the updater generates eight mips for rough-specular sampling;
- the IBL runtime derives validity-aware diffuse spherical harmonics and retains vanilla cubemaps per direction when dynamic validity is missing.

The active Community Shaders runtime log on 2026-08-20 proves this path is not dormant. It initialized a `128 x 128`, eight-mip environment pair, dispatched stereo generation, atomically published a validated radiance/validity pair, activated an exact material consumer, published diffuse SH, and applied the continuous ambient transform.

This system is view-rotation stable because radiance is indexed by world direction rather than current screen coordinate. It is a strong fallback for distant and peripheral reflections. It remains a single view-centered environment probe, so nearby reflected objects have parallax error and walking requires positional invalidation or a probe grid. Its current update shader also states that positional history and near-player rejection are not yet present.

Therefore, reproducing the same environment owner inside GPFIX would duplicate a committed subsystem and create later merge work. The cleaner production path is to use GPFIX only to finish and qualify current-frame SSLR, then blend SSLR confidence into the existing Community Shaders dynamic IBL provider. A GPFIX-only copy is justified only if strict standalone A/B evidence is required before touching the existing provider.

The user selected the strict standalone A/B. GPFIX now owns a deliberately smaller test implementation rather than a copy of the complete IBL runtime:

- two private `128 x 128 x 6` radiance/validity cube pairs;
- equal-precision `R16G16B16A16_FLOAT` premultiplied radiance and `R32_FLOAT` validity;
- exact post-raytrace capture from the reflection-free `t3` scene color, linear `t0` depth, and 1,360-byte `b12` camera buffer;
- an `8 x 8 x 1` stereo compute update over six cube faces;
- current per-eye world-to-clip rows `b12[63..70]`;
- bounded directional history with `0.995` unseen-direction decay and `0.85` visible-direction history blend;
- exact draw-scoped `t4`, `t5`, and `s4` binding with full retained-state restoration;
- full retained compute-state restoration for `t0..t3`, `u0..u1`, `s0`, `b11..b12`, the compute shader, and class instances;
- no readback, query, map, copy, file I/O, or allocation in the per-frame update.

The custom SSLR shader transforms its reflected view direction through `b12[20..22]` and samples the shared world cube. The first generation blended current SSLR and world radiance by current hit confidence; a complete current-eye miss used available world history. Until the first cube update, zero validity preserved current SSLR behavior.

This first standalone generation has one mip and no camera-position invalidation. It is intended to qualify stationary headset rotation, stereo stability, off-screen directional retention, visible update stepping, and ghosting. Walking, teleporting, or changing cells can retain stale view-centered radiance until decay; production transfer must add position-aware invalidation and roughness mips before it can replace the complete Community Shaders provider.

## First headset qualification

The first standalone runtime test confirmed off-screen retention. A reflected source remained after leaving the current eye image and then disappeared gradually. This is the expected transition from current-eye SSLR to retained world-direction radiance followed by `0.995` validity decay.

The fresh GPFIX log independently confirmed the implementation boundary:

- private cube initialization completed;
- the first `128 x 128 x 6` stereo cube published;
- the exact custom raytrace executed 224 times in the observed interval;
- `t4` was a six-face radiance cube at `128 x 128`;
- `t5` was a six-face `R32_FLOAT` validity cube at `128 x 128`;
- no first-transaction rejection was logged.

This proves history publication, exact draw binding, and visible off-screen decay. It does not yet prove world-direction lock, stereo equality, acceptable update stepping, or movement invalidation. The next headset discriminator is whether the retained reflection stays fixed relative to the world while the HMD rotates, rather than merely surviving while sliding with the screen.

## World-source-only A/B

An expanded retention-cone candidate was implemented locally, then discarded before qualification when the symptom was clarified. Delaying history decay cannot remove movement while current screen-space SSLR remains the selected high-confidence source.

The next diagnostic changes only source selection. Wherever world-direction validity exceeds `0.05`, the raytrace output uses world radiance exclusively even if current SSLR also found a valid hit. Current SSLR remains only for initial or uncaptured directions. This deliberately removes current-screen ownership from already captured reflections and tests one binary fact:

The first world-only run also exposed a history-storage defect: retained reflections shifted toward yellow as they faded. The runtime log proved that the private cube was active, so this was not vanilla IBL fallback. The original premultiplied history used `R11G11B10_FLOAT`; blue has less mantissa precision than red and green, and repeated decay plus validity normalization amplified the channel error at low validity. The standalone history now uses `R16G16B16A16_FLOAT`, which gives all three color channels equal precision. Validity remains separate in `R32_FLOAT`, and the alpha channel carries the matching validity as diagnostic redundancy.

- if headset yaw and pitch stop moving the retained reflection, the remaining movement was caused by keeping high-confidence current SSLR in the blend;
- if the reflection still follows the headset, the reflected view-to-world transform or the cube's world-direction projection is wrong.

This is a diagnostic fidelity tradeoff: one view-centered cube cannot reproduce local parallax. It is not the final production blend. The result determines whether production should use world radiance as the primary distant source or first correct the cube transform.

## Immutable stationary-direction A/B

The world-only result exposed the current headset-frustum update footprint as a moving circular region. The next strict test removes rotation from cache ownership without falsifying either eye camera. Every cube direction retains the radiance captured with its highest screen-interior confidence. A later observation replaces it only when its confidence is higher; once a direction reaches full confidence, headset rotation cannot refresh, decay, or move it. Previously unseen directions can still be filled by looking around.

This mode deliberately retains stale radiance after translation, teleportation, moving objects, lighting changes, weather changes, and cell transitions. It is valid only as a stationary discriminator. A production implementation needs position and scene-discontinuity invalidation before it can retain this ownership rule during normal play.

The headset test disputed this cause. Pitch-dependent movement remained unchanged, while immutable highest-confidence selection introduced severe flicker and visible loss of color fidelity. The candidate was removed and the equal-precision temporal history restored. This result places the remaining motion before cache replacement policy: either the reflected view-to-world lookup direction or the world-cube projection changes incorrectly with headset pitch.

The next source audit found the vertical error in cube construction. The reflected view-to-world transform uses the verified `b12[20..22]` inverse-view rotation and is consistent with the stock prepass. The cube writer, however, generated every face with the opposite V sign from Direct3D `TextureCube` addressing. Horizontal U signs were correct. Therefore yaw could appear nearly stable while pitch sampled radiance written for the vertically mirrored direction inside each face. The isolated correction changes only the six cube-face V signs and retains the equal-precision temporal history, world-source selection, per-eye projection, and all cache parameters.

## Complete hot A/B controls

GPFIX now creates and retains both stock and corrected SSLR shader objects at the exact stock creation boundaries. The render hooks select pre-created objects from atomic INI state; hot switching performs no shader creation, compilation, allocation, or I/O in the render path. The active controls are:

```ini
[SSLR]
bEnableFullFix=1
bRawReflectionWorld=1
```

`bEnableFullFix=0` binds the original stock horizontal blur vertex shader, prepass pixel shader, raytrace pixel shader, and all four stock reflection-composite pixel shaders. It also stops and clears the private world-radiance history on the render thread. `bEnableFullFix=1` binds the complete corrected suite and starts from a cleared world history after each off/on transition. While the full suite is enabled, `bRawReflectionWorld=1` selects the black raw-reflection diagnostic composite and `0` selects the corrected normal game composite with cubemaps and material modulation. The controller polls the complete INI transaction every 250 ms; the selected objects take effect at the next matching shader bind.

## Movement-owned geometry history

The first movement-safe generation adds a third `128 x 128 x 6` cube to each private history set. It uses `R32G32B32A32_FLOAT` and stores one point-sampled geometry record per world direction:

- local samples store world position in `xyz` and capture distance in `w`;
- distant or zero-depth samples store the capture origin in `xyz` and `-1` in `w`;
- zero means no geometry ownership.

The update compute shader reconstructs distance from the exact linear view depth, the selected eye's ordinary inverse projection at `b12[32..39]`, and the verified current eye position adjustments at `b12[59]/[60]`. It retains no CPU copy and performs no staging, mapping, readback, query, or per-frame allocation. The raytrace shader point-samples the geometry record before accepting cached radiance. Local confidence falls with angular disagreement and camera displacement relative to capture distance; distant data survives ordinary translation; all data rejects a large origin discontinuity. The compute update repeats the same rejection before history can be republished.

The current-origin row order was checked directly against FO4VR rather than inferred from the conflicting reconstructed struct labels. `FUN_141D93910` writes the `0x550`-byte camera buffer and copies renderer-root `+0x2590`, `+0x25A0`, `+0x25B0`, and `+0x25C0` to buffer offsets `0x3B0`, `0x3C0`, `0x3D0`, and `0x3E0`, respectively. The independently verified renderer family identifies `+0x2590/+0x25A0` as current eye 0/1 and `+0x25B0/+0x25C0` as previous eye 0/1. Thus current origins are `b12[59]/[60]`; the interleaved current/previous labels in one local convenience struct are incorrect.

The first headset run reported no large visual change. The fresh runtime log proved the intended path executed: the 14,720-byte update shader dispatched `16 x 16 x 6` with `RGBA16F`, `R32F`, and `RGBA32F` outputs at `u0..u2`; the 14,884-byte raytrace shader consumed the three cube SRVs at `t4..t6`; no update rejection or shader fallback occurred. This subtle result is expected because geometry ownership changes only movement-stale local history and preserves the qualified stationary result and distant history.

## Distance-owned production source blend

The raytrace no longer gives every valid world-history direction unconditional ownership. A current-eye hit can contribute only when it is both geometrically reliable and local. Full current ownership ends at `64` game units and fades to zero by `256`; hit confidence must exceed `0.65` before it contributes. The two terms multiply, so long, peripheral, separated, or otherwise weak hits remain world-history owned. If movement rejection or missing coverage removes world validity, a valid current hit remains available. If neither source is valid, the normal corrected reflection composite falls through to its cubemap; the raw diagnostic composite remains black. This preserves sharp local parallax without returning distant reflections to headset-screen ownership.

## World-space reflected-ray key

The remaining horizon-pitch failure predates GPFIX and remained materially unchanged through the cache work: the same pavement reflected trees when viewed horizon-down but changed to sky when the HMD pitched above the horizon. The fresh run used the raw diagnostic composite, so vanilla cubemap fallback cannot own that sky result. The cache neither introduced nor corrected the original direction defect.

The coordinated prepass/raytrace contract now removes the rotating view basis from the persistent key. The prepass reconstructs its incident ray and decoded normal as before, converts both to world space through the verified inverse-view rotation, applies the existing world-Z normal adjustment, reflects in world space, and oct-encodes `reflectedWorld`. The raytrace decodes that world-stable key, uses it directly for world-history lookup, and transforms it through the current view rotation only to march the selected eye's current depth. Thus current-frame screen intersection remains eye-local while headset pitch cannot rotate the stored/query key from a tree direction into a sky direction.

Runtime result: unchanged. The fresh log proved that the 3,952-byte world-key prepass and 15,700-byte matching raytrace both executed with no fallback. Because the prior view-to-world round trip was algebraically equivalent before octahedral storage, this result disputes basis storage as the primary cause while preserving the cleaner contract.

The next one-run diagnostic replaces raw reflection radiance with `saturate(reflectedWorld * 0.5 + 0.5)`. For one fixed pavement point, RGB must remain fixed through HMD pitch if the world ray is stable. A color change attributes the failure to receiver/normal/incident-ray construction before cache lookup. Stable color attributes it to world-radiance capture/projection at a fixed direction. The diagnostic must be removed immediately after this binary headset result.

Runtime result: the color was stable for the same physical location through up/down and screen-left/right movement. It changed only when the actual world-facing direction changed north/south, which is expected. The reflected world ray is therefore stable. The RGB diagnostic was removed immediately.

The remaining capture path projected a direction by multiplying `float4(worldDirection, 0)` through the unjittered world-to-clip matrices at `b12[63..70]`. Those matrices are proven for camera-relative positions, not pure directions, and include FO4VR position-adjust ownership. The corrected capture now explicitly rotates the world direction through shared view rows `b12[0..2]` and then projects it through the selected eye's projection rows `b12[4..11]`. No translation or position-adjust term participates. This isolates exactly the screen ray for a world direction and prevents headset pitch from remapping a tree direction to a sky pixel during cube update.

The first headset run with this correction was unchanged. The fresh log proves that the corrected raytrace and cube update executed, so this is not a DLL or shader-selection failure. The next binary isolation removes current-frame ray-march radiance from raw reflection-world output. While `bRawReflectionWorld=1`, the raytrace publishes only the persistent world-radiance cube for the stable reflected-world key. Capture and history updates continue. The corrected normal composite retains the production distance/confidence blend. If the transition remains in raw mode, capture/update owns it; if it disappears, current ray-march source selection owns it.

The pure world-history headset run was also unchanged. Current-frame ray marching therefore does not own the tree-to-sky transition. The next isolation separates live capture replacement from cube lookup: populate history while `bRawReflectionWorld=0`, then hot-change it to `1`. Raw mode publishes only the stored world source and freezes the already-populated front cube; it performs no capture dispatch and no front/back publication until raw mode is released. A stable frozen reflection proves live capture/replacement owns the defect. A moving frozen reflection instead proves the cube lookup/filtering direction remains unstable.

The frozen-cube run retained the transition, and `GPFIX.log` independently records that freezing activated after population. The stored cube cannot change in this state, so the remaining owner is the lookup key. Local FO4VR binary verification confirms that camera-buffer rows `0..3` and `20..23` are a matrix/inverse pair built from the same renderer matrix; the view/world basis is not the unresolved term. The prepass still derived its incident direction by normalizing a position reconstructed with depth-dependent clip Z. The next correction separates direction from distance: native depth reconstruction continues to supply receiver view Z, while an ordinary per-eye inverse projection of the same screen coordinate at fixed clip Z supplies the camera ray used for the world reflection key. This removes depth and compressed near/far ownership from the angular key without changing the material normal, world basis, receiver distance, ray marcher, cache, or composite.

The fixed-clip incident-ray run was also unchanged. The exact 4,088-byte prepass executed, and the log records both requested populated-cube freezes. The user now describes the changing region as a circular flashlight or spotlight centered in front of the headset, with the strongest disruption outside the main circle and at the periphery. This changes the next discriminator: determine from a headset recording whether the boundary is screen-locked, world-locked to the frozen capture cone, or surface/reflection-direction locked. Those three motions respectively implicate final screen lookup/composition, directional cube coverage, or receiver/normal reflection geometry. Do not modify another algebra term until this motion is classified visually.

The user classified the circle as screen-locked. The prepass retained one stock-facing predicate after the earlier angular gate was removed: it produced a reflection key only when `dot(normal, viewDirection) >= 0`. Across a wide VR projection, that predicate defines a camera-centered facing hemisphere and can make rejected peripheral pixels form a circular flashlight boundary. The reflection equation is invariant to normal sign, so the predicate is not required to choose a reflection direction. The isolated correction removes only this rejection; material eligibility, normal detail and world-Z adjustment, fixed-clip incident ray, world transform, cube history, and composition remain unchanged.

The facing-gate removal was unchanged; the log proves that the exact 4,000-byte gate-free prepass executed and that the populated cube froze. The next raw diagnostic displays ownership rather than radiance. Red is frozen stored directional validity. Green is stored validity after movement/geometry acceptance. Yellow means both accept; red-only means geometry rejects; black means the frozen cube has no stored coverage. If the flashlight boundary is visible in red, the captured directional footprint owns it. If stored red stays uniform but green forms the boundary, geometry ownership owns it. If both masks stay uniform while the former radiance circle is absent, the circle belongs to directional radiance content or later sampling rather than acceptance.

The mask result was stable and predominantly yellow. Only a faint red outer border showed geometry rejection, with rare black at the extreme captured-coverage boundary. These minor boundaries do not account for the strong radiance flashlight. The strong circle therefore belongs to radiance mapping, not stored coverage, movement acceptance, or final screen sampling. The retained cube is captured from the HMD origin, while a local reflected ray starts at the pavement or wall receiver. Sampling the cube with that reflected direction as if it began at the HMD creates view-centered parallax error for trees and other local sources. The next production candidate uses the existing world-position geometry cube to iteratively parallax-correct local samples from the reconstructed receiver world position. Distant/sky samples retain ordinary directional lookup. Local samples are accepted only when the corrected stored source lies within a bounded cube-texel angular error of the receiver reflection ray.

The iterative local cube correction was unchanged and is removed. A single view-centered radiance cube does not contain the actual reflection result attached to each pavement receiver, so changing only its read direction cannot preserve that local result reliably. The replacement path adds a GPU-only surface-attached screen history. After the exact raytrace draw, GPFIX copies its current reflection target, reconstructs and stores the matching receiver world position for every packed-eye pixel, and retains the exact camera buffer used for that transaction. On the next draw, the shader projects the current receiver through the retained camera, samples the previous reflection only inside the same eye, and accepts it only when the stored and reconstructed receiver world positions agree within a bounded tolerance. Raw mode recursively republishes an accepted surface history result, while falling back to world-direction radiance for disocclusion or invalid reprojection. Normal production mode is unchanged during this qualification. The transaction is GPU-only: no staging, CPU readback, blocking query, per-frame allocation, or file I/O participates.

The surface-attached history did not change the tree/sky behavior. It also reduced frame rate and made reflected hands visibly blurry or lagged, proving that the extra full-screen copy, geometry pass, and one-frame reflection ownership added cost and temporal contamination without solving the primary circle. The complete surface-history subsystem and the preceding ineffective local parallax iteration were removed immediately. GPFIX returned to the pre-history `7198ec0` source state: fixed incident ray, gate-free prepass, directional world history, raw freeze, and no added full-screen temporal resources or passes.

The user then clarified that the trees remain visible in the same headset view when their pavement reflection changes to sky. Missing off-screen source data and guard-band rendering are therefore not the explanation; no guard band will be implemented for this defect. The next diagnostic validates cube coordinate algebra independently. In raw mode, every cube UAV texel stores its own normalized `cubeDirection` encoded as RGB with full validity. The raytrace samples that cube through normal `TextureCube` addressing, decodes the stored direction, subtracts its actual reflected-world query direction, and displays the absolute error amplified eight times. A correct cube write/read round trip is black except for minor interpolation error. A colored circle, face seam, vertical mirror, or axis pattern proves that cube face construction and sampling disagree. Raw mode updates this procedural cube continuously and does not freeze history during this diagnostic.

The cube write/read round trip was nearly black, so face construction, UAV orientation, and `TextureCube` lookup agree. The next diagnostic moves one stage earlier. For every cube direction, each accepting eye projects the direction through the current visible-field path, inverse-projects the resulting local UV with that eye's ordinary inverse projection, transforms the reconstructed ray back to world space, and stores the absolute direction error amplified eight times. Black means the visible-field projection and inverse projection agree. Color identifies an axis error; magenta means neither eye accepted the direction. This test uses no scene radiance, tree depth, reflection history, or material blend.

The projection round trip produced the same moving magenta region as the real defect. Magenta means the HMD-origin directional capture rejected the pavement's local reflected direction in both eyes. This does not mean the tree is outside the visible images: a receiver-to-tree direction beginning on pavement is not the same direction as an eye-to-tree view ray beginning at the HMD. The directional world cube therefore cannot decide whether that visible local source is available. The next raw diagnostic removes world-cube ownership completely. It displays only a current-eye raytrace hit and returns black on a miss. If visible trees remain reflected across pitch, the production fix is to select current SSLR by valid hit/confidence rather than suppressing it by hit distance. If the same failure remains, the current per-eye ray marcher still owns it.

Current-only output did not fix the defect, but the close-room test separated two behaviors. Reflections compress across some mirror-like walls while the reflected wall is still visible; only after the reflected source exits the actual eye image does the current-only result become black. The latter is normal screen-space source loss and belongs to the cache/fallback. The former is the incorrect in-screen defect. The next A/B replaces decoded material/G-buffer normals with geometric normals derived from `ddx/ddy` of the reconstructed receiver position. It preserves the receiver, fixed-clip incident ray, world transforms, ray marcher, depth crossings, scene-color sampling, and current-only output. If compression disappears, material-normal reconstruction/space owns it. If compression remains, ray projection/intersection owns it.

The geometric-normal A/B completely removed the wall-reflection compression, the moving circle, and the tree-to-sky failure. The reflection ray was being bent by decoded material/G-buffer normal variation; the defect was not cube orientation, eye projection, missing visible source data, or the ray marcher. Production keeps the geometric macro surface normal for reflection-ray traversal. Normal-map detail remains in the game's material and lighting shading, but no longer distorts the ray intersection itself. The full cache suite is restored with continuous updates in both normal and raw-composite modes. Source ownership is also corrected: a valid visible current hit owns by geometric confidence at any hit distance. The world cache owns misses and weak hits, including sources that actually leave the selected eye image; it no longer replaces a valid distant tree hit solely because the hit is farther than 256 units.

Final headset qualification: the combined production build is reported fully correct. Close-room wall reflections no longer compress, trees no longer change into sky through HMD pitch, world-history retention works when sources genuinely leave the eye image, and the earlier temporal-history hand blur and frame-time regression are absent. The qualified implementation is commit `291fc51`: geometric reflection-ray normals, confidence-owned visible hits at any distance, continuous world history, raw full-suite inspection, and corrected normal composite. The next reflection task is the separate water shader path, using the approved local ENB generator port as reference evidence. AO head-rotation stability remains the following independent target.

## Revised production blend

For a reflective surface, select radiance in this order:

1. high-confidence current-eye SSLR hit for local parallax and sharp detail;
2. world-direction dynamic IBL where cube validity exists, with roughness-driven mip selection;
3. corrected vanilla cubemap for directions not yet captured by dynamic IBL.

The transition must use hit confidence, eye-local boundary distance, trace travel, geometric agreement, and material roughness. It must not use raw screen-center distance alone, because that would preserve a visible center-focused transition. Far and peripheral hits should shift gradually toward world-direction IBL before current SSR coverage collapses.

Diffuse light bleed can use the existing validity-aware SH result as directional ambient bounce. True local GI needs multiple positioned probes with visibility or distance moments; one view-centered cube cannot stop radiance from leaking through nearby walls.

## Required safety gates for temporal history

- exact shader and draw identity;
- independent left/right history and no packed-eye crossing;
- verified previous/current matrix ownership;
- device-loss and resize cleanup;
- complete D3D11 state restoration;
- no I/O, allocation, or unbounded logging in the draw path;
- fail closed to current SSLR plus corrected cubemap;
- deterministic invalidation on cell load, teleport, large camera discontinuity, and target-size change.

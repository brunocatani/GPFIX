# FO4VR native water reflection stereo research

## Scope

This work preserves Fallout 4 VR's native water rendering and supplies a
stereo-safe screen-space reflection ray from the real water surface. It does
not port ENBliterator's cubemap reflection blend and does not replace water
with ENBliterator rendering.

## Corrected two-pass classification — 2026-08-21

There are two independent broken water consumers. Earlier experiments and
color diagnostics targeted only the close pass. They did not test far water.

### Close/full-quality water

- Descriptor: `WaterColor_0000021C`
- Stock DXBC: `8228` bytes, FNV-1a `EA529A783C995AAE`
- Native inputs include full packed scene color `t1`, full packed hardware
  depth `t7`, and half-resolution reflection textures `t9/t10`.
- Stock close water is supposed to receive reflection. The corrected GPFIX
  ray removed the mismatch but then produced no accepted hits, so close water
  appeared to have no reflection. That absence is not correct behavior.
- Root implementation defects found after that run:
  1. `R24_UNORM_X8_TYPELESS` depth was read from `.y` instead of `.x`, which
     supplied zero depth to the marcher.
  2. temporary registers nested inside dynamic `CB12[...]` indices were not
     remapped when the template body was injected. Top-level operands were
     remapped, but camera-row selectors still read unrelated stock registers.
- Both defects are corrected in the current transformer. Close water remains
  independently disabled in the active INI until the far pass is qualified.

### Far/LOD water

- Descriptor: `WaterColor_00010204`
- Stock DXBC: `3948` bytes, FNV-1a `C659ECB8D949D9DD`
- Checksum words: `7C6F9966 7057B978 08E8A8C6 F7C238CF`
- Live draw: packed `5376x2880`, about 2604 executions in the captured run.
- Stock shader samples and temporally blends `t9/t10` at the far-water screen
  pixel. It never creates a reflection ray from its own water normal and
  receiver. The sampled reflection therefore belongs to the opaque receiver
  behind the transparent water, which explains HMD-relative motion and stereo
  disagreement.
- The far pass does not declare scene color `t1`, scene depth `t7`, or sampler
  `s1`. Its live `t1` binding is `R16G16_UNORM`, not scene radiance, and `t7`
  is null. A direct copy of the close patch would therefore be invalid.
- Current GPFIX injects the corrected water ray immediately after the far
  shader normal is normalized. It adds exact `s1/t1/t7` declarations, maps
  the far pass's own normal, raster position, eye index, and eye-relative
  receiver into the shared ray contract, and replaces only the native
  reflection value before the unchanged water composite.
- Around only the corrected far-water draw, GPFIX binds the latest validated
  reflection-free R11G11B10 scene radiance captured by the exact SSLR pass,
  creates/caches an SRV for the current read-only hardware depth target, binds
  a private clamp sampler, and restores all three native slots after the draw.
- The exact transformed far blob is accepted by WARP `CreatePixelShader`.
  Disassembly confirms dynamic camera indices use remapped scratch registers,
  `t1/t7/s1` declarations are present, and corrected `r5` replaces native
  reflection `r2` immediately after the stock `t9/t10` temporal blend.

Water work is temporarily paused while SAO is tested. Both independent water
reflection replacements are disabled; their source and evidence are retained:

```ini
[Water]
bEnableStereoFix=0
bEnableFarStereoFix=0
bShowRayDirection=0
```

## Exact visible-water pass

The exact stock pixel shader is present four times in the authoritative local
`Shaders012_VR.fxp` and is used by Water descriptor `0x0000021C` plus its
aliases.

- DXBC size: `8228`
- FNV-1a: `EA529A783C995AAE`
- DXBC checksum words:
  `E6317B53 00B124E8 04F357A5 F27F3D61`
- Canonical extracted copy:
  `F:\fo4dev\PROJECT_ROCK_V2\.tmp_gpfix_fxp_extract\shader_1970_PS_0x004bf618.dxbc`

Live GPFIX shader-contract captures prove that this pass is a two-instance
stereo draw into the packed headset target:

- output and depth: `5376x2880`
- side-by-side viewport: true
- planar reflection inputs `t9` and `t10`: each `2688x1440`, array size 1
- full-atlas scene/refraction input `t1`: `5376x2880`
- full-atlas depth input `t7`: `5376x2880`

This resource shape isolates the mismatch. The stock shader computes packed
atlas UV in `r1.xy` and uses it directly for both one-eye-sized reflection
textures:

```text
sample_l r4, r1.xyxx, t9,  s9,  l(0)
sample_l r5, r1.xyxx, t10, s10, l(0)
```

The left eye therefore reads the left half of each planar texture and the
right eye reads the right half. The water surface, depth, and final output are
already stereo; only these reflection reads use the wrong X domain.

## Falsified consumer-UV experiment

The first experiment treated `t9/t10` as one-eye textures and expanded each
eye to their full normalized X range. The headset result was severely broken:
the reflection detached from the world, moved with the tracked view/hand, and
looked like a corrupted map. This experiment is falsified and was removed.

The local flat/VR shader comparison explains the failure. Flat Fallout 4 uses
the same normalized `r1.xy` samples with a single-eye output. FO4VR keeps those
samples but binds `t9/t10` at half the packed output resolution in both axes.
They are therefore downsampled copies of the complete packed stereo atlas, not
ordinary one-eye images. Each eye is intentionally stored at half horizontal
resolution inside them. The stock normalized coordinate is correct.

The removed experiment inserted:

```text
mul r10.x, r7.x, l(2.0)
mov r10.y, r1.y
```

The implementation, hot toggle, build verifier, and patch tool were deleted
after the failed headset result. GPFIX now binds the complete stock water
shader again.

## ENBliterator reference boundary

The local ENBliterator source was used to identify and validate the exact
visible-water pass and its live stereo draw contract. Its water feature adds a
new cubemap/Fresnel reflection layer through `t3`, `s3`, and `b13`. That is an
ENB-style feature and is intentionally not part of this vanilla correction.

## Producer trace

GPFIX captured the exact `t9/t10` D3D11 resource identities from the stock
consumer, followed later render-target bindings back to the producing draw,
and recorded the producer pixel/vertex shader identities and complete
execution contract. The completed trace performed no visual replacement and
was removed from the next candidate.

The runtime trace completed on 2026-08-21. `t9` is produced by the exact
qualified GPFIX SSLR raytrace shader:

- PS FNV-1a: `DE6B0021781626F7`
- bytecode size: `15424`
- output: `2688x1440`, packed stereo
- inputs: full `5376x2880` depth and scene color, half-resolution packed
  direction/view-depth buffers, and the three GPFIX world-history cubes
- paired VS FNV-1a: `3DCFD48A0EC17B4F`, `352` bytes

This proves the raw SSLR atlas itself is the same per-eye output already
qualified on ordinary materials. The water mismatch is not created by a
separate broken water-reflection producer.

The actual boundary is the water consumer design. Water is forward rendered
after the deferred SSLR prepass. It never contributes its own surface position
or animated normal to that prepass. The stock water shader samples `t9/t10` at
the water pixel, but those reflection rays were generated for the opaque
geometry behind the transparent water. Each eye therefore retrieves a valid
reflection for a different underlying receiver, which creates binocular
rivalry even though the raw SSLR atlas and packed UV are correct.

The FO4VR `TESWaterReflections::Update` function at `0x1407CA020` was also
verified. It owns a `BSCubeMapCamera`, updates two of six cubemap faces per
call, and rotates through the faces. That path feeds the optional `t3`
cubemap used by ENBliterator's added water feature. The stock visible-water
shader does not declare `t3`, so that producer is not the source of this native
`t9/t10` mismatch.

## Removed A/B control

The temporary control below no longer exists because its implementation was
falsified:

```ini
[Water]
bEnableStereoFix=1
```

- `1`: removed failed experiment
- `0`: stock water

## Per-eye water-raytrace candidate

The next candidate leaves the packed raw atlas intact and injects a dedicated
32-step screen-space ray into the exact stock water pixel shader. It uses:

- the real eye-relative water receiver from the stock vertex output;
- the final animated water normal already computed by the stock pixel shader;
- the stock eye index;
- the existing `CB12` per-eye projection and inverse-projection matrices;
- the already-bound full-resolution scene depth `t7` and scene color `t1`.

Only a geometrically qualified hit replaces the stock `t9/t10` reflection
RGB. Misses retain the native reflection. The native reflection alpha,
Fresnel, water color, distortion, refraction, fog, lighting, and final output
remain stock. The candidate is exact-identity gated and has a complete stock
shader fallback plus hot A/B control:

```ini
[Water]
bEnableStereoFix=1
```

The transformed shader is `16576` bytes, passes D3D11 WARP shader creation,
keeps the stock declarations and final output, and has SHA-256
`899A98E52E2143DD9713CE9C180E7AD66FF9DCBA472F162FBC0F78AF99D05FB3`.

The first headset run proved that this transformed shader was active in all
four exact water variants. The left eye was mostly correct, while the right
eye was absent or flickered with view direction. The cause was the injected
receiver reconstruction: it transformed `v1.xyz` with only the XYZ parts of
`CB12[0..2]` and therefore discarded each row's W translation. The stock
water vertex shader already publishes the exact translated view-space
receiver in `v5`. The follow-up candidate maps the injected receiver directly
to `v5`, while it leaves the ray direction, projection, hit qualification,
blend, cache, water alpha, and all stock shading unchanged.

## Validation status

- failed consumer-UV candidate: removed
- complete stock water restoration: built and auto-deployed
- native `t9/t10` producer trace: complete
- per-eye water-raytrace shader transformation: passed
- D3D11 WARP `CreatePixelShader`: passed
- first headset run: injection active; right-eye receiver reconstruction failed
- translated `v5` receiver correction: active, but the eye mismatch and
  head-coupled movement remained unchanged
- reflected-world-direction diagnostic: built and auto-deployed behind the
  hot `bShowRayDirection` control; first result was direction-dependent
  magenta/orange and always different between the two eyes
- midpoint-anchored water ray: built and auto-deployed; headset result pending
- first midpoint run: invalid because runtime rejected all four transformed
  shaders (`attempts=4`, `accepted=0`, `fallbacks=4`) and bound stock water
- midpoint template declaration correction: built and auto-deployed;
  headset result confirmed the diagnostic active, but the reflected-world
  color remained mismatched and head-coupled
- midpoint incident-direction diagnostic: built and auto-deployed; headset
  result remained mismatched and head-coupled, so the normalized water vertex
  receiver is not a valid angular camera-ray source
- fixed-clip screen incident direction: built and auto-deployed; headset
  diagnostic shader accepted and executed, but the later stock water
  composite diluted its encoded color into an inconclusive visual
- fixed-clip production reflection: diagnostic disabled in the active INI;
  not yet qualified because the user clarified that the prior run showed no
  diagnostic colors
- final-output direction diagnostic: built and auto-deployed; headset result
  was uniformly black in the tested water direction; the exact 9,408-byte
  shader executed 435 draws with zero fallback
- bright-floor final-output diagnostic: built and auto-deployed; headset
  produced a fully white river because the `[0.5,1.0]` range was clipped by
  the active exposure/tonemap
- low-luminance chroma direction diagnostic: built and auto-deployed; headset
  qualified: the complete river was uniformly purple, matched between both
  eyes, and did not move or change with HMD rotation
- fixed-clip production reflection: selected in the active INI for direct
  headset qualification; real reflections remained mismatched and head-coupled
- reflected-direction diagnostic: near purple stable, but far orange/yellow
  mismatched and head-coupled, isolating animated-normal basis ownership
- screen-reconstructed receiver plus detail-preserving geometric normal basis:
  reflected-direction diagnostic qualified as uniformly purple, matched
  between both eyes, and stable under HMD rotation
- real stable-basis water raytrace: selected in the active INI for headset
  retained the original mismatch, HMD movement, and intermittent eye loss
- shared midpoint-world stereo hit raytrace: built and auto-deployed as a
  reproduced the exact original behavior unchanged
- corrected-only water reflection ownership: built and auto-deployed; headset
  removed the mismatch but produced no screen-space reflection hits
- corrected camera-to-surface receiver sign: built and auto-deployed; headset
  result pending

## Remaining unknowns

The receiver-position correction did not change the defect, so receiver
translation is no longer the primary candidate. The stock shader evidence
also confirms that GPFIX uses Bethesda's packed-eye UV, `t7.y` depth channel,
depth remap, eye selector, and inverse-projection rows. The next discriminator
replaces only the corrected reflection radiance with
`saturate(reflectedWorld * 0.5 + 0.5)` while forcing visible alpha. A fixed
surface should have nearly equal direction color in both eyes and should not
rotate with the HMD. A mismatched or screen-following color attributes the
defect to the animated-normal/view-vector basis before ray marching. Stable
direction color attributes it to per-eye projection, depth intersections, or
hit selection after the ray is formed.

The first diagnostic run showed a different direction color in every eye.
The production water ray had used the eye-specific vertex view vector, so the
two rays diverged before projection and small differences could turn into a
hit for one eye and a miss for the other. The next candidate applies the same
eye-origin contract already qualified in GPFIX's ordinary reflection path:

- `CB12[59]` and `CB12[60]` supply the two world-space eye origins;
- each eye-relative water receiver is translated to their midpoint;
- the animated water normal is transformed into the shared view basis;
- one midpoint incident/reflection direction is constructed;
- that shared direction starts at each eye's exact water receiver and is
  projected separately through the matching eye matrix.

This retains per-eye projection and scene sampling. It removes only the
unstable per-eye incident-ray divergence. The ray diagnostic now transforms
the midpoint view ray back through `CB12[20..22]` before RGB encoding, so its
color should be world-stable and nearly equal between the eyes.

The first midpoint headset run did not exercise this code. Adding eye-origin
rows 59 and 60 expanded the compiled template declaration from `CB12[48]` to
`CB12[61]`, while the exact transformer validator still required 48 rows.
It rejected every candidate before D3D shader creation and deliberately fell
back to the complete stock shader. The validator and build regression now
require the new exact `{b12, 61 rows}` contract.

The corrected runtime then accepted all four water variants. Its encoded
reflected-world direction was still purple/orange by view direction, different
between eyes, and coupled to HMD rotation. This locates the unstable value
before projection and depth-hit selection, but reflection combines the
midpoint receiver with the animated normal. The next diagnostic encodes only
the midpoint incident direction transformed back through `CB12[20..22]`.
Stable/matched incident color isolates the animated-normal basis; another
mismatched result isolates receiver midpoint conversion or the camera
matrix-pair assumption.

The midpoint incident color was unchanged. The water vertex receiver is valid
as the per-eye ray origin, but normalizing that translated position does not
provide the stable angular camera ray needed for reflection. The next
candidate adopts the already-qualified ordinary SSLR contract: reconstruct a
direction from the packed eye-local UV through the selected eye's ordinary
inverse projection at fixed clip Z `0.5`, transform that direction through
the shared world/view basis as needed, and keep the water vertex receiver only
as the ray-march origin. Depth and receiver translation can therefore no
longer rotate the reflection angle as the HMD moves.

The runtime accepted all four fixed-clip variants with zero fallback, and the
9,324-byte diagnostic shader executed 195 draws. The user did not see a clear
color overlay because the injection replaces only the native reflection term;
Bethesda's subsequent Fresnel, refraction, water-color, lighting, and fog
stages dilute that term before final output. This is not a fallback result.
That run is visually inconclusive rather than a production qualification.
The diagnostic transformer now inserts a separate presentation body after the
stock shader's complete final RGB calculation and immediately before return.
It overwrites final water RGB with the encoded direction, so no downstream
water stage can erase it. The active production INI selects this final-output
diagnostic with `bShowRayDirection=1`.

The first final-output run was black. Runtime identity and execution prove the
presentation body was present and selected, so downstream water shading and
fallback are excluded. A signed unit direction encoded as `d * 0.5 + 0.5`
can be very dark for the tested direction. The diagnostic now remaps every
component into `[0.5, 1.0]`; black is mathematically impossible while relative
direction color remains visible.

The low-chroma run produced a uniform purple river in both eyes, with no color
movement during head rotation. This cleanly qualifies the fixed-clip incident
direction as stereo-matched and world-stable. The water vertex receiver is no
longer used to derive the reflection angle. The active INI now sets
`bShowRayDirection=1` for the reflected-direction qualification.

Disabling the incident diagnostic restored the real water and reproduced the
full eye mismatch and HMD-coupled reflection movement. The incident-angle fix
is therefore necessary but insufficient. The next candidate also removes
`v5` as the raw ray origin: it reconstructs the origin along the qualified
eye-local fixed-clip direction, preserves exact distance from interpolated
original `v1.xyz`, and uses `v5` only to resolve handedness.

The reflected-direction diagnostic then showed mostly stable purple, but a
far yellow/orange region remained mismatched and moved with the HMD. Because
the incident-only input was stable and no projection or depth tracing
participates in this diagnostic, the added animated water normal owns that
region. The current shader derives a geometric view-space normal from
`ddx/ddy` of the reconstructed water receiver, orients it to the stock normal,
builds a stable world-X/world-Y tangent basis, and reorients the stock animated
normal components into that basis. Ripple detail is retained; only the
unstable base orientation is replaced. The same reflected-direction chroma
diagnostic remains enabled for headset qualification before the real
raytrace is hot-selected.

The resulting reflected-direction run was uniformly purple, identical between
the eyes, and stable through HMD rotation. This qualifies the complete
pre-march water geometry contract: fixed-clip incident, screen-reconstructed
receiver distance/handedness, geometric base normal, and reoriented animated
ripple detail. The active INI now sets `bShowRayDirection=0`, selecting the
real water raytrace in the same runtime session for projection/depth-hit and
final reflection qualification.

The real stable-basis raytrace still reproduced the original full defect.
Because incident, ripple-normal basis, receiver distance, and reflected world
direction are independently qualified, the remaining owner is the independent
per-eye screen-space intersection path. Each eye could still select a
different depth crossing or miss while the other eye hit.

The current testbed candidate converts the receiver and reflected direction
to one midpoint-world coordinate system using current eye origins
`CB12[59]/[60]`. Every ray step is projected into both eyes, both depth buffers
are reconstructed back into midpoint world, and the earliest valid union
crossing supplies one shared world hit. That hit is then reprojected into the
current eye only for scene-color sampling. This preserves per-eye color
parallax while preventing separate hit ownership. It doubles depth projection
and reconstruction work inside water reflection pixels; runtime cost must be
qualified before production adoption, with no silent sample or resolution
reduction.

The shared-hit result was also exactly unchanged. The visible-path audit then
identified why corrected geometry could not own the result: the blend mixed
corrected RGB into the original `t9/t10` sample by corrected confidence but
always preserved the original native reflection alpha. On misses and weak
hits the broken opaque-receiver reflection returned outright; on accepted
hits the later stock water composite still used native alpha to give that
source ownership. The corrected work therefore could be active without a
materially different visible output.

The current blend now publishes the corrected reflection RGBA directly. A
qualified hit carries its own confidence. A miss publishes zero confidence,
which makes the unchanged downstream stock water shader retain the stable
base water/environment color it computed before `t9/t10`. This removes only
the invalid native screen-space term; it does not add ENBliterator cubemap
reflection or remove Bethesda's base water shading.

The corrected-only run retained stable water with no eye mismatch, proving the
broken native term was the complete visible mismatch owner, but it showed no
screen-space reflections because the corrected marcher produced no accepted
hits. Exact stock instructions explain the miss: Bethesda normalizes the
original surface-to-eye vertex vector and explicitly negates it when placing
the camera-to-surface position. GPFIX had aligned its already-correct inverse-
projected camera-to-surface ray to that opposite vertex vector, flipping the
receiver behind the camera. The current candidate removes that alignment and
uses the fixed-clip inverse-projected direction directly, multiplied only by
the exact interpolated water distance.

The bright-floor result was uniformly white. Final presentation is therefore
proven, but exposure makes simple absolute RGB unsuitable. The current
mapping removes the minimum encoded component, normalizes the remaining
chroma, and outputs it in `[0.02,0.18]`. At least one channel is low and one is
high for every non-degenerate direction, so the result is saturated at low
luminance and cannot become uniform white or black under the same exposure.

```ini
[Water]
bEnableStereoFix=1
bShowRayDirection=1
```

# Fallout 4 VR Shadow Caster Admission

**Status:** active reverse engineering  
**Primary target:** Fallout 4 VR 1.2.72  
**Comparison target:** flat Fallout 4 local PDB/Ghidra image

## Purpose

This document maps the boundary where visible scene geometry becomes a shadow
render pass. It also tests the claim that Fallout can submit two overlapping
ground representations into the same shadow map.

The static binary can establish which object and shader families are eligible.
It cannot identify a specific ground mesh, form, or winning depth sample without
a runtime identity capture.

## Verdict vocabulary

- `CONFIRMED` means that independent binary or local-header evidence supports
  the identity and behavior.
- `PARTIAL` means that the broad behavior is established, but one or more field
  meanings remain unnamed.
- `INCONCLUSIVE` means that runtime evidence is still required.
- `DESIGN` means a proposed implementation, not recovered stock behavior.

## Central accumulator admission boundary

### Flat Fallout 4

`BSShaderAccumulator::RegisterObject_ShadowMapOrMask` is at `0x14282D800`.
The flat shader-accumulator dispatch table installs it in four shadow-related
slots. The function receives a geometry/group pointer, its shader property, and
the accumulator whose render mode is stored at accumulator `+0x560`.

The function performs this sequence:

1. Read the shader-property flags at property `+0x30`.
2. Reject the object immediately when flag `0x04000000` is set.
3. Dispatch `NVFlex::DebrisInstanceGroup` through its dedicated group helper.
4. Dispatch `BSInstanceGroup` through `0x1428A1DC0`.
5. Dispatch ordinary geometry through shader-property virtual slot `+0x160`,
   the flat `GetRenderPasses_ShadowMapOrMask` slot.
6. Stamp property `+0x60` with the current accumulator time when passes exist.
7. Walk the linked render-pass list through pass `+0x38`.
8. Route pass type `0x0B` to accumulator bucket 9 and other pass types to the
   default shadow bucket through `0x1428809B0`.

The local CommonLib header independently identifies property flag
`0x04000000` as `BSShaderProperty::EShaderPropertyFlag::kDecal`.

**Verdict:** ordinary decals do not enter this main shadow-map collector.

### Fallout 4 VR

The equivalent VR dispatch table is based at `0x146879860`. Its four matching
shadow slots point to `0x14281C730`.

The VR function preserves the flat admission contract:

- it rejects `kDecal` at property flag `0x04000000`;
- it routes `BSInstanceGroup` through `0x1428D8630`;
- it routes ordinary geometry through shader-property virtual slot `+0x170`;
- it stamps the property with the current frame/accumulator value;
- it inserts each returned pass into a bucket indexed by pass type and view.

The different property virtual offset is an executable-layout difference. The
VR `BSLightingShaderProperty` vtable confirms that its shadow pass generator is
`vfunction46` at `0x1427A3250`, reached through `+0x170`.

Unlike flat FO4, this VR collector contains no `NVFlex::DebrisInstanceGroup`
branch. Its only recovered special geometry family is `BSInstanceGroup`.

**Verdict:** the central shadow-caster architecture is shared, but the flat Flex
debris special case is not part of the recovered VR path.

## Geometry and shader families

| Family | Flat behavior | VR behavior | Admission implication |
|---|---|---|---|
| Ordinary `BSGeometry` with `BSLightingShaderProperty` | Property shadow-pass generator at `0x1427CD790` | Property shadow-pass generator at `0x1427A3250` | Main opaque, terrain, LOD, alpha-tested, and grass-compatible path |
| `BSGrassShaderProperty` | Inherits the lighting implementation | VR implementation is also marked inherited | Grass can share the lighting caster generator |
| `BSInstanceGroup` | Dedicated helper `0x1428A1DC0` | Dedicated helper `0x1428D8630` | Stock already supports instanced/grouped shadow pass expansion |
| `NVFlex::DebrisInstanceGroup` | Dedicated collector branch | No branch in recovered VR collector | Flat-only comparison evidence; do not port blindly |
| `BSDistantTreeShaderProperty` | Generic pass path for eligible modes | Equivalent class exists; runtime pass identity remains to capture | Distant trees are a distinct shader family, not proof of terrain duplication |
| `BSEffectShaderProperty` | Has a shadow/mask-compatible pass generator | Equivalent family exists | Effect materials require separate counts because alpha/blend semantics differ |
| `BSWaterShaderProperty` | Its named shadow/mask override only emits a special mode-`0x0E` technique `0x10800` | VR `0x142829180` has the same mode-`0x0E`-only contract | Water returns no pass for the recovered ordinary directional/frustum/parabolic shadow modes |
| Decal property | Rejected before pass generation | Rejected before pass generation | A lower layer implemented only as a decal cannot cause ordinary shadow-map draws through this path |

### Precombined geometry identity

FO4VR `BSCombinedTriShape::BSCombinedTriShape` at `0x141D820C0` writes geometry
type byte `0x0F` at `BSGeometry` runtime offset `+0x198`. The local CommonLib
layout independently identifies this byte as `BSGeometry::RUNTIME_DATA::type`.

The serial packed shadow traversal at `0x141D4F0E0` and `0x141D4F490`
contains a dedicated geometry-type-`0x0F` grouped-run state machine. It:

- retains the current combined geometry pointer and run index;
- reads the combined run length from the geometry;
- scans packed classification bytes for the run;
- carries continuation state across a `0x3A70` packed-page boundary;
- invokes the accumulator once when the required group transition is reached.

This is positive evidence that precombined geometry is coalesced before the
ordinary shadow accumulator callback. It does not mean one precombined cell is
one final D3D draw. The combined group can still expand into several shader
passes, segments, materials, and submitted draws.

FO4VR `BSMultiIndexTriShape` and `BSLODMultiIndexTriShape` use distinct geometry
type bytes `0x07` and `0x06`. They are not the type-`0x0F` combined-run contract
and must be counted separately.

### Landscape material identities

FO4VR and flat both contain distinct
`BSLightingShaderMaterialLandscape` and
`BSLightingShaderMaterialLODLandscape` classes. Their corresponding virtual
feature/classification values match across binaries:

| Material class | FO4VR constructor | Flat constructor | Recovered virtual value |
|---|---:|---:|---:|
| `BSLightingShaderMaterialLandscape` | `0x14280FA80` | `0x142829C20` | `0x13` |
| `BSLightingShaderMaterialLODLandscape` | `0x142810300` | `0x14282A4B0` | `0x12` |

These materials remain under `BSLightingShaderProperty` pass generation. They
do not receive a separate central shadow collector. Runtime capture can
therefore distinguish full landscape, LOD landscape, precombined geometry,
and ordinary static meshes by material RTTI/value plus geometry RTTI/type.

The exact semantic name of virtual values `0x12` and `0x13` must not be inferred
from the current CommonLib enum without a vtable/prototype correction. Their
cross-binary class identities and values are confirmed; their labels remain
provisional.

### Water exclusion from ordinary shadow depth

VR `BSWaterShaderProperty` uses `0x142829180` at the property virtual selected
by the central collector. It emits one pass only when its render mode is
`0x0E` and a global enable byte is set. The pass uses technique `0x10800`.
For other modes it returns null.

The ordinary lighting shadow generators use their shadow-oriented modes, not
water mode `0x0E`. Water therefore does not generate ordinary directional,
frustum/focus, or parabolic shadow depth through this collector. Water may
participate in a separate mask/reflection operation, which must not be counted
as an ordinary caster draw.

## Lighting-property shadow pass behavior

The flat function at `0x1427CD790` and VR function at `0x1427A3250` are close
architectural matches with VR-specific layout and render-mode shifts.

Recovered shared behavior includes:

- only two shadow-oriented accumulator modes are accepted in addition to the
  ordinary render modes;
- flat accepts modes `0x12` and `0x18`; VR accepts `0x12` and `0x19`;
- property/material alpha and fade state can suppress the pass;
- alpha-test, skinned, landscape, LOD landscape, LOD object, two-sided, vertex
  color, tree, and related flags alter the generated technique or pass type;
- the functions create linked `BSRenderPass` objects, not direct D3D draws;
- cached pass state can be cleared and rebuilt when material, fade, or render
  mode state changes.

The local property flag catalog identifies the relevant bits:

| Bit | Name |
|---:|---|
| 1 | `kSkinned` |
| 9 | `kCastShadows` |
| 14 | `kMultiTextureLandscape` |
| 25 | `kTesselate` |
| 26 | `kDecal` |
| 33 | `kLODLandscape` |
| 34 | `kLODObjects` |
| 36 | `kTwoSided` |
| 57 | `kAlphaTest` |

The pass generator uses the landscape and LOD bits to select techniques. It
does not establish that two objects with those bits refer to the same physical
surface.

`kCastShadows` is not tested at the final accumulator function. The effective
scene-object gate is instead recovered from `NiAVObject`.

### Effective `NiAVObject::ShadowCaster` gate

The local CommonLib `NiAVObject` layout defines:

```text
ShadowCaster() = NOT ((flags >> 40) & 1)
```

In other words, NiAVObject flag bit 40 is an inverted no-shadow bit.

FO4VR split-result materialization at `0x1427E05F0` resolves the object and
requires bit 40 to be clear before it walks the object's bound/node records and
calls the object-to-cascade mask path. It also rejects app-culled objects through
flag bit 0.

Flat `BSPreCulledObjects::AddToShadowCullingGroup` at `0x14280A160`
independently applies the same two tests before appending resolved objects into
the flat `BSCullingGroup`:

- app-culled flag bit 0 must be clear;
- inverted no-shadow flag bit 40 must be clear.

This is the shared flat/VR effective caster gate before pass generation.

The asset/property flag `BSShaderProperty::kCastShadows` remains relevant to
asset setup and material state, but the exact load/update function that maps it
into the NiAVObject no-shadow bit has not been recovered. Runtime optimization
must use the effective `NiAVObject::ShadowCaster()` state. It must not infer
eligibility from the shader-property bit alone.

## Existing grouping is not sufficient batching

`BSInstanceGroup::GetRenderPasses` already expands a group through one
specialized path. It:

1. rejects an empty instance group;
2. requests shader-property shadow passes for shadow/mask modes;
3. attaches instance-specific technique bits and geometry;
4. creates per-pass instance data when absent.

This proves that stock Fallout has an instanced shadow representation. It does
not prove that static references, precombined pieces, terrain patches, or
repeated non-grouped meshes reach it. Runtime counters must separate:

- objects routed through `BSInstanceGroup`;
- ordinary geometries that create one or more passes;
- number of logical instances per group;
- number of final D3D draw calls per group/pass;
- compatible ordinary draws that could have been grouped but were not.

FO4VR auto-group candidate visitor `0x1427F8880` confirms that stock grouping
is selective. It requires rigid `BSLightingShaderProperty` geometry, rejects a
skin instance, filters alpha/property combinations, and keys candidates by
geometry identity plus a hash of material class, selected textures, alpha
state, and relevant feature bits. Transform is stored per instance and is not
part of the key. Finalizer `0x1427F6510` creates a scene group only for buckets
with more than one source.

Therefore repeated mesh identity alone overestimates the remaining batching
opportunity. The useful metric is ungrouped compatible shadow-pass identity
after existing global groups have been counted.

Precombined `BSCombinedTriShape` is a second, different grouping mechanism. It
must be measured as:

- one combined traversal group;
- number of packed records/segments represented by the group;
- returned render-pass count;
- final draw count and index count by material/state key.

Do not combine `BSInstanceGroup` and `BSCombinedTriShape` statistics. Their
ownership, pass expansion, and compatibility rules differ.

## Two-ground-layer hypothesis

### What the binary proves

- The central collector has no semantic check for "upper ground" or "lower
  ground."
- Decals are rejected.
- App-culled objects and objects with the effective NiAVObject no-shadow bit
  are rejected before cascade materialization/pass generation.
- Ordinary lighting geometry, landscape variants, LOD landscape, and instance
  groups can all produce shadow passes when upstream visibility and material
  rules admit them.
- The stock cascade-volume test can admit two overlapping bounds into the same
  cascade. It does not compare their light-space depths before pass creation.
- No recovered CPU stage proves that one admitted caster will lose every depth
  sample to another caster.

Therefore, if two physical ground representations are ordinary shadow-casting
lighting geometries with overlapping bounds, both can reach pass generation
and submission. This is a supported mechanism, not proof that a specific FO4
cell contains such a pair.

### What remains inconclusive

- whether the reported lower layer is ordinary geometry, landscape, an LOD
  representation, a type-`0x0F` precombined piece, an instance group, or a
  decal;
- whether both representations are active in the same loaded cell and frame;
- whether both have `kCastShadows` in their effective material/property state;
- whether both enter the same directional cascade and temporal partition;
- whether the lower draw wins any depth sample;
- whether burrow animation or cell state can expose the lower representation.

### Safe conclusion

A hard-coded node, material, landscape, or "second layer" exclusion is not yet
safe. A conservative light-space depth test is the general solution: reject a
candidate only when every covered tile proves that a nearer accepted opaque
caster already wins.

## Required runtime identity capture

The minimum capture point is the VR collector at `0x14281C730`, before pass
insertion. The capture must be read-only and rate-limited.

Record these fields for every candidate and returned pass:

### Frame and shadow output

- frame number and accumulator mode;
- shadow-light family and stable light identity;
- directional cascade/split index;
- VR temporal partition and destination resource identity;
- eye/view index when the accumulator exposes one.

### Object identity

- geometry pointer and geometry RTTI/NiRTTI;
- parent/group pointer and group RTTI;
- shader-property pointer and full 64-bit property flags;
- full `NiAVObject` flags, including app-culled bit 0 and no-shadow bit 40;
- shader-material pointer and material type;
- form/reference identity when recoverable without an unsafe ownership walk;
- root/node name and mesh/NIF identity when available from stable engine data;
- world bound center/radius and conservative AABB;
- static, dynamic, skinned, landscape, LOD, precombined, and instance-group
  classifications.

### Pass identity

- number of returned passes;
- pass pointer, type bytes `+0x4C/+0x4D`, technique field, and linked-list
  position;
- target accumulator bucket;
- final submitted draw count, index count, instance count, and shader state.

### Duplicate and depth evidence

- normalized object/mesh/material key;
- overlapping object pairs in the same output;
- light-space rectangle and nearest/farthest depth interval;
- whether an earlier opaque caster fully covers the rectangle at a nearer
  conservative depth;
- optional GPU pipeline-statistics sample for submitted triangles and depth
  work;
- debug-only rejection replay that compares the unmodified and conservatively
  reduced shadow maps.

Pointer identity alone is not enough. One precombined owner can expose several
geometries, and two different references can legitimately use the same mesh.

## Profiler hook boundaries

Recommended observation points, in order:

1. Umbra/precomputed result processor `0x14277EFD0` for returned object IDs.
2. Cascade-mask producer `0x1427E1ED0` for one object-to-cascade mask.
3. Packed-context writer `0x141D4F840` for materialized object identity and
   classification flags.
4. Shadow accumulator collector `0x14281C730` for candidate-to-pass expansion.
5. Accumulator insertion/helper path for bucket and pass counts.
6. Final render submission for actual D3D draw/triangle/instance counts.

These points distinguish five different causes of cost:

- broad upstream visibility results;
- duplicate per-cascade materialization;
- objects that reach the accumulator but generate no pass;
- objects that generate several passes;
- passes that become separate D3D draws.

## Overhaul implications

1. Preserve and reuse the stock object-to-cascade mask.
2. Remove per-object-per-cascade locks before widening worker count.
3. Count `BSInstanceGroup` separately and keep its stock semantics.
4. Add conservative block and light-space depth rejection before pass creation.
5. Group compatible surviving ordinary geometry only after runtime state-key
   capture proves equivalence.
6. Never classify water, effects, alpha-tested foliage, or deforming geometry
   as permanent opaque occluders without a specific proof.
7. Treat flat Flex debris as comparison data only; it is not a VR feature
   contract.

## Current verdicts

| Claim | Verdict |
|---|---|
| Decals enter the main directional/focus shadow collector | `DISPUTE` |
| VR has a dedicated `BSInstanceGroup` shadow path | `CONFIRMED` |
| Flat and VR have identical special group families | `DISPUTE` |
| Stock already performs some instanced shadow expansion | `CONFIRMED` |
| Landscape and LOD flags can alter shadow pass generation | `CONFIRMED` |
| Effective caster admission uses `NiAVObject::ShadowCaster()` | `CONFIRMED` in flat and VR |
| Shader-property `kCastShadows` alone is a sufficient runtime gate | `DISPUTE` |
| Water is an ordinary directional/frustum/parabolic depth caster through this collector | `DISPUTE`; its override is mode `0x0E` only |
| Stock performs conservative light-space depth occlusion before every shadow draw | `DISPUTE` for the recovered path |
| Two overlapping ordinary caster geometries can both reach one shadow output | `CONFIRMED` as an architectural possibility |
| Fallout always renders two physical ground layers in the tested cell | `INCONCLUSIVE` |
| A named lower-ground exclusion is safe | `DISPUTE` without runtime identity and exposure proof |
| Runtime identity and depth capture can settle the claim | `CONFIRMED` as the required validation method |

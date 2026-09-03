# Fallout 4 VR Conservative Light-Space Shadow Occlusion

**Status:** production design; implementation requires caster/proxy capture and
runtime profiling

## Missing capability

Bethesda's Umbra path proves whether an object may be relevant through baked
tome/cell/portal visibility. It does not prove that another opaque caster is
closer to the light at every shadow texel the candidate could occupy.

The missing rejection is:

```text
candidate projected region is fully covered by guaranteed opaque geometry
and candidate nearest possible light depth is behind the farthest guaranteed
occluder depth across that region
```

When true, the candidate cannot change the shadow depth map. Removing it is
quality-neutral regardless of whether the camera can see the candidate.

## Pipeline position

```text
stock Umbra/previs candidates
    -> stock multi-cascade AABB mask (0x1428E9C30)
    -> conservative static-occluder test
    -> packed cascade materialization (0x1427E0760)
    -> accepted-object capture
    -> pass expansion
    -> submission
    -> GPU depth raster
```

The test must occur before accepted-object capture to remove CPU and GPU work.
Hardware depth rejection alone is too late.

The highest-value integration point is after `0x1427E1ED0` has produced the
stock object-to-cascade mask and before `0x1427E0760` takes one lock and appends
the object into every intersecting cascade context. A static metadata cache
keyed by stable object/geometry identity must supply the conservative bounds and
occluder class without walking materials in this hot function.

If metadata is absent or ambiguous, keep the object. A later pass-aware check
before `0x14281C730` can collect evidence, but it cannot recover the earlier
query-worker lock and packed-materialization cost.

## Occluder authority

First-stage occluders must be guaranteed opaque and stable:

- terrain triangles that are part of the visible upper surface;
- opaque static/precombined building geometry;
- explicit occlusion proxies contained within real solid geometry;
- material with no alpha test, refraction, fade hole, or non-occluder flag;
- no movable, animated, destructible, openable, or settlement-edited object
  unless its invalidation is tracked.

Do not use a complete object AABB as an occluder. An AABB can cover empty space
around the mesh and create false caster rejection.

### Recovered caster authority

Use the effective stock gates before consulting the proxy cache:

- `NiAVObject` app-culled bit 0 must be clear;
- inverted no-shadow bit 40 must be clear, matching
  `NiAVObject::ShadowCaster()`;
- the stock object-to-cascade mask must contain the output bit.

Do not use shader-property `kCastShadows` alone as runtime authority. Both flat
and VR enforce the effective NiAVObject state before shadow accumulation.

Recovered classes provide safe first metadata categories:

- type-`0x0F` `BSCombinedTriShape` can supply static precombined triangles only
  when every included segment used as coverage is guaranteed opaque;
- `BSLightingShaderMaterialLandscape` and
  `BSLightingShaderMaterialLODLandscape` are separately identifiable and must
  not be conflated;
- type-`0x06`/`0x07` LOD/multi-index geometry requires its own generation and
  overlap policy;
- water is not an ordinary shadow-depth caster through this collector and is
  not a guaranteed opaque occluder;
- decals are rejected by the central collector and must not create coverage;
- alpha-tested, two-sided, effect, skinned, animated, and destructible content
  remains candidate-only in the first implementation.

## Conservative tile representation

For each directional cascade, build a low-resolution light-space grid. A tile
stores:

- a conservative coverage mask;
- light-near depth for every covered subcell, or an equivalent conservative
  aggregate after full coverage is proved;
- generation of the light matrix and static-occluder set.

A safe raster rule for one projected opaque triangle is:

1. divide each coarse tile into a small fixed subcell mask;
2. mark a subcell only when its complete area is inside the projected
   triangle, not when a single sample is inside;
3. store the farthest triangle depth over the complete subcell;
4. combine coverage from several triangles without treating an uncovered
   gap as filled;
5. declare a tile fully covered only when every subcell is guaranteed covered;
6. use the farthest guaranteed occluder depth across the full tile.

This deliberately underestimates occlusion. Uncertain edge tiles remain
visible.

## Candidate test

For a candidate geometry or conservative group bound:

1. retain the stock cascade-intersection mask from `0x1428E9C30`;
2. expand the world bound for skinning, animation, wind, displacement, and
   transform uncertainty owned by that class;
3. project all bound corners into each selected cascade's light space;
4. compute the conservative map rectangle and nearest possible candidate
   depth;
5. reject only if every overlapped coarse tile is fully covered and the
   candidate nearest depth is behind every tile's farthest guaranteed
   occluder depth plus a conservative bias;
6. accept on clipping, near-plane crossing, invalid projection, missing proxy,
   uncertain material, or generation mismatch.

The test is independent of the eye camera. An eye-hidden caster remains when it
can alter shadow depth.

## Duplicate-ground-layer application

If an upper terrain surface completely covers a lower burrow-support surface
from the current light direction, the upper terrain proxy fills the relevant
light-space tiles. The lower layer's nearest depth is behind those tiles and
is rejected naturally.

When a burrow opening, terrain hole, cell transition, or light angle exposes
the lower surface, coverage is incomplete and the layer remains. No node name,
material ID, or hard-coded “lower ground” exclusion is required.

This is the correct way to exploit the reported duplicate-layer behavior
without breaking creatures or special cells.

## CPU architecture

### Static proxy cache

Create immutable proxy batches per attached cell/precombined group. Cache:

- conservative triangles or inner hulls;
- world bounds;
- material/occluder eligibility;
- cell generation and world-origin generation.
- source geometry type, material RTTI/classification, and effective
  NiAVObject shadow flags;
- exact segment subset accepted as guaranteed opaque coverage.

Do not rebuild mesh proxies in the frame hot path.

### Parallel grid build

- bin proxy batches into cascade grid ranges;
- give workers disjoint tile ranges or private tile masks;
- raster conservative coverage and depths;
- merge private masks/depths deterministically;
- reuse the grid only when the light matrix and proxy generations are exact.

### Parallel candidate classification

Run candidate tests inside the proposed fused cascade traversal. One loaded
bound can be tested against every selected cascade. Write rejection reasons and
accepted output masks to thread-private shards.

## Dynamic occluders

Do not use dynamic occluders in the first implementation. They require exact
transform, animation, destructible, and visibility generations.

Dynamic casters may still be rejected behind static guaranteed occluders. This
is safe because only the occluder must be stable.

A later dynamic layer can rebuild every frame in private grids and compose
with static coverage, but it must remain conservative during movement.

## Local lights

Directional cascades are the first target because they use one orthographic
light-space projection and dominate large exterior coverage.

Frustum lights can use the same design with their perspective projection.
Parabolic lights need projection-aware bounds and two possible map entries.
Do not reuse orthographic depth rules for a parabolic map.

## Adaptive resolution

The occlusion grid is not the shadow map and does not reduce visible shadow
resolution. Its resolution controls rejection precision only:

- too coarse: fewer objects are rejected, but quality remains correct;
- too fine: higher CPU and memory cost;
- incorrect non-conservative coverage: missing shadows.

Choose grid and subcell resolution from measured crossover. The grid can adapt
to caster count and proxy density without changing rendered quality because a
lower precision only fails open.

## Alternative GPU paths

### Hardware occlusion queries/predication

Can avoid some GPU raster but still requires CPU draw submission and can add
query latency. It does not solve the primary draw-call bottleneck.

### Compute culling plus indirect draws

Useful for large homogeneous instanced batches. D3D11 cannot express one
general heterogeneous multi-draw list, so it does not replace CPU submission
for arbitrary Fallout materials and meshes.

### GPU Hi-Z readback

Current-frame readback would stall. Delayed results require conservative
history and complete invalidation. Use only after the CPU design is measured.

## Failure behavior

Fail open and use stock rendering when:

- proxy cache is missing or stale;
- light/cascade generation changes during the job;
- world origin shifts;
- a cell attaches/detaches;
- a material is not guaranteed opaque;
- the candidate bound is invalid or crosses unsupported clipping;
- worker output capacity is exceeded;
- equivalence diagnostics detect inconsistent generations.

## Validation

For every rejected draw, a diagnostic mode must retain:

- geometry/reference/material identity;
- world and light-space bounds;
- cascade/light/map index;
- covered tile rectangle;
- nearest candidate depth and stored occluder depths;
- proxy identities that supplied coverage;
- stock draw/pass identity;
- stock geometry group, returned-pass count, prepared-packet count, and final
  draw-range count;
- whether the stock draw produced any winning depth sample.

Acceptance requires:

- zero changed final depth samples for all rejected draws in validation mode;
- zero missing visible shadows in stereo image/headset comparison;
- correct burrow events, terrain holes, settlement edits, destructibles, cell
  transitions, sun motion, weather, and world-origin shifts;
- measured total-frame gain after including grid construction.

## Verdicts

| Claim | Verdict |
|---|---|
| Umbra already performs baked portal/tome occlusion | `CONFIRMED` |
| Umbra proves per-shadow-map depth redundancy | `DISPUTE` |
| Conservative light-space depth can reject fully hidden casters | `DESIGN`, mathematically valid with guaranteed coverage |
| This can remove hidden lower terrain without hard-coded exclusions | `DESIGN`, runtime ground-layer capture required |
| Camera visibility alone is a safe caster test | `DISPUTE` |
| Effective NiAVObject shadow flags are available before cascade materialization | `CONFIRMED` |
| Precombined type `0x0F` AABB is safe as an occluder | `DISPUTE`; conservative triangle/subcell coverage is required |

# FO4VR Shadow Draw-Call Reduction

**Status:** architecture design from verified pass/submission boundaries;
runtime draw census pending  
**Goal:** reduce CPU driver and submission cost without removing visible or
off-screen contributing casters

## Why this is separate from visibility

Visibility and light-space occlusion reduce the number of casters. Draw-call
reduction changes how surviving compatible casters are submitted. Both are
required: perfect batching of unnecessary casters still wastes GPU work, while
perfect culling can leave thousands of small CPU draw calls.

FO4VR pass expansion at `0x14281C730` walks linked passes and appends them into
an accumulator grid with 69 output slots per category. Final renderer callables
flow through one `RenderSubmissionThread`. This produces two distinct CPU
costs:

- pass discovery, classification, and bucket writes;
- D3D11 state binding and individual draw submission.

The final boundary confirms that stock bulk preparation is already
state-aware. `0x141D97AA0` compares and updates renderer state for each prepared
packet. It still loops every packet and every packet draw range serially;
`0x141DA51E0` issues one renderer draw-method call for each range. Another sort
alone cannot remove this driver/submission cost.

D3D initialization `0x141D9BC60` proves that `0x146235AB0` is the immediate
`ID3D11DeviceContext`. The final calls are therefore known exactly:

- vtable `+0x60`: `DrawIndexed`;
- vtable `+0x68`: `Draw`;
- vtable `+0xA0`: `DrawIndexedInstanced`;
- vtable `+0xA8`: `DrawInstanced`.

Shadow-scoped interception of these four methods is the authoritative draw
census. Pass or packet counts are supporting evidence, not substitutes.

## Exact first target: repeated static meshes

The lowest-risk draw reduction is instancing identical static opaque shadow
casters. An instance batch requires an exact compatibility signature:

- vertex and index buffers and draw range;
- input layout and primitive topology;
- shadow shader permutation;
- rasterizer cull mode and depth bias;
- alpha-test state and texture/sampler identity;
- two-sided and special material flags;
- skinning, morphing, tessellation, and deformation mode;
- target shadow map/cascade and viewport;
- world-origin generation.

Only world transform and other explicitly instance-safe constants may differ.
Unknown constants split the batch. This begins with repeated static opaque
objects such as common architecture pieces and props. It excludes actors,
weapons, animated geometry, destructibles, settlement objects with untracked
state, and alpha-tested foliage until separate equivalence is proved.

### Stock grouping that must be measured first

Stock FO4VR already has two different grouping contracts:

1. `BSInstanceGroup` uses the dedicated collector/helper path at
   `0x14281C730 -> 0x1428D8630` and creates instance-specific pass data.
2. `BSCombinedTriShape` writes geometry type `0x0F`. Packed traversal
   `0x141D4F0E0`/`0x141D4F490` recognizes this type, carries its grouped run
   across packed pages, and calls the accumulator at a completed group
   boundary.

Neither contract proves that the result is one D3D11 draw. A combined or
instanced traversal object can still expand by material, segment, technique,
pass type, cascade, and temporal partition.

The census must therefore report:

- logical ordinary objects;
- `BSInstanceGroup` groups and logical instances;
- type-`0x0F` combined groups and represented packed records/segments;
- render passes returned by each group;
- final draws, indices, and instances submitted by each pass.

The static execution path now gives stronger family-specific contracts:

- one `BSInstanceGroup` pass becomes one `DrawIndexedInstanced` call, not one
  call per logical instance;
- one type-`0x0F` `BSCombinedTriShape` pass normally becomes one
  `DrawIndexed`-family call;
- one type-`0x0A` `BSMultiStreamInstanceTriShape` pass can emit several draws,
  one per active internal segment;
- one bulk prepared packet can emit several draws according to its draw-range
  count at packet `+0x0C`.

### Reusing the stock `BSInstanceGroup` shadow path

FO4VR already contains the complete data and shader contract needed to batch
compatible ordinary BSLighting casters:

- `BSInstanceGroup` size is `0x3A10`;
- source geometry pointers are stored in the array at group `+0x1A0`;
- source count is at `+0x1B0`;
- one group has fixed storage for `0x3840 / 0x60 = 150` instance records;
- current accepted instance count is at `+0x3A00`;
- each record is exactly `0x60` bytes;
- `0x1428D7BD0` and `0x1428D7F90` build the records from live source objects;
- `0x1428D8630` builds shadow/mask instanced passes;
- `0x1428D8940 -> 0x142891190 -> 0x141D8ECA0` uploads the records and issues
  one `DrawIndexedInstanced` per returned pass.

The final 96-byte record contains:

- a three-row affine world transform;
- per-instance material/color data;
- specular/alpha-related values;
- emissive color and multiplier;
- alpha-test reference when present.

Stock builders calculate the complete record even for shadow use. In
particular, they walk source material/property state and execute three `powf`
conversions per accepted instance. That work can be unnecessary for an opaque
depth-only shadow permutation, but it must not be removed from static call
shape alone.

Capture the exact instanced shadow VS/PS pair and reflect every consumed
instance element. If the opaque shadow permutation reads only the transform
portion, an output-local builder can preserve the stock `0x60` stride and
shader while writing only the consumed fields. This removes property walks
and color conversion without changing the draw or depth. Alpha-tested and
material-dependent permutations retain the complete record until their input
usage is independently proved.

The group clones the first source geometry's lighting property at group
`+0x178` and uses the first valid source geometry as the common draw geometry.
Consequently, source geometries must share the complete buffers, draw range,
shader material, textures, pass permutation, raster state, deformation mode,
and every non-instance constant. The existing record permits only the values
actually encoded there to vary per instance.

The stock global group builder at `0x1427F6510` is not safe to reuse directly
for shadow-only batching. Add helper `0x1428D8390` sets source-object flag
`0x800000000`, clones the first property, and the builder attaches the group
to the normal scene. Routing ordinary objects through it would alter their
main-view ownership and rendering.

That builder also proves that FO4VR already auto-constructs some global
instance groups. It receives a pre-grouped source array, creates a group only
when the array contains more than one object, adds every source, and attaches
the result to the scene. The upstream compatibility-key producer is not yet
recovered. Phase 0 must therefore distinguish objects already represented by
`BSInstanceGroup` from compatible ordinary draws that remain ungrouped; the
theoretical saving must not count existing stock instancing twice.

The upstream compatibility producer is now recovered at `0x1427F8880`. It
walks scene geometry and admits only a constrained rigid BSLighting subset:

- the object/subtree must not be app-culled;
- geometry must exist and have no skin instance at geometry `+0x180`;
- property at geometry `+0x178` must be `BSLightingShaderProperty`;
- selected property and alpha combinations are rejected;
- an alpha-enabled geometry is admitted only through the recovered compatible
  property branch.

It constructs one 64-bit grouping key:

```text
high 32 bits = hash(40-byte material/texture/alpha descriptor)
low  32 bits = geometry identity at geometry +0x188
```

The 40-byte descriptor contains the material classification, selected texture
identities, alpha enable/source/destination state, and relevant lighting
feature bits. Transform is intentionally absent because it is encoded per
instance. Candidates with the same key are collected, and finalizer
`0x1427F6510` creates a group only when a bucket contains more than one source.

This changes the likely batching opportunity:

- identical eligible rigid props may already be stock-instanced;
- ordinary draws that remain can be genuinely incompatible, unique geometry,
  or excluded from global grouping;
- opaque shadow depth can have a narrower compatibility signature than the
  main view because many colors and textures do not affect depth;
- alpha-tested shadow depth must retain the exact opacity texture, UV,
  threshold, and permutation;
- a shadow-local batch may combine stock buckets split only by main-view state,
  but only after their generated shadow pass descriptors are proved identical.

The profiler must report both the stock global key and a normalized
shadow-pass key. Potential draw reduction is the difference between existing
stock instance groups and compatible shadow-only groups, not the number of
repeated mesh pointers alone.

The quality-neutral shadow design is instead:

1. perform stock caster admission for one specific shadow output;
2. group only complete-signature-compatible opaque, rigid instances;
3. construct an output-local transient instance group or equivalent stock
   group packet without changing source-object flags or scene membership;
4. use Bethesda's existing record builder and instanced shadow permutation;
5. suppress only the corresponding ordinary shadow passes for that output;
6. retain the group, cloned property, geometry, and source lifetimes until the
   queued draw completes;
7. split groups above 150 instances while retaining stable source order.

This can eliminate draw calls without a replacement shadow shader for the
compatible BSLighting subset. Alpha-tested, tessellated, skinned, morphed,
animated, destructible, or unknown permutations remain ordinary draws until
their exact stock instance permutation is proved.

This prevents a false optimization estimate that counts an already grouped
precombined cell as hundreds of independent accumulator calls, or assumes a
single accumulator call is already one final draw.

## Multi-draw architecture under D3D11

D3D11 does not make heterogeneous draw calls free. Three increasingly broad
designs are available.

### 1. Identical-mesh instancing

Use one indexed-instanced draw for objects sharing the complete signature.
For compatible BSLighting casters, prefer the recovered stock
`BSInstanceGroup` 96-byte record and existing instanced shadow permutation.
A replacement vertex shader is required only for families the stock instance
contract cannot represent.

This is the best first GPU submission optimization because geometry and
material identity are unchanged.

### 2. Static mega-buffer batches

Pack compatible static geometry into shared vertex/index buffers, retaining
base-vertex/index ranges and instance metadata. This permits larger batches
but adds lifetime, streaming-cell, world-origin, and memory-fragmentation
requirements. It is appropriate only for immutable precombined/cell groups.

### 3. Indirect or GPU-built draw arguments

Compute/light-space culling can compact visible instances and produce indirect
arguments. This reduces CPU draw enumeration but still requires compatible
state groups. It is a later architecture, not a substitute for signature
grouping or conservative culling.

## Pass descriptor reuse

Before changing GPU submission, remove repeated CPU pass discovery. A
frame-local or generation-keyed descriptor stores:

- pass pointer and category;
- shader permutation and required state signature;
- immutable buffer/material references;
- special update owner and frame-stamp requirements.

It must not cache world transforms, cascade constants, atlas rectangles, or
dynamic skinning output. Invalidate when the shader-property/pass-list
generation changes.

VR BSLighting cached-pass clear is `0x1427A52E0`. It clears several linked
pass-list owners and releases auxiliary state. Property `+0x60` and pass-state
`+0xBC` are frame stamps, not persistent mutation generations. The first
descriptor cache must therefore be frame-local. A cross-frame cache requires
an external property generation plus property/object/cell lifetime tracking.

Fused multi-cascade traversal can load one descriptor and emit an output mask
instead of repeating the linked-list walk for each cascade.

## Submission threading

The immediate D3D11 context remains single-owner and ordered. Parallel
workers may prepare immutable draw packets and instance buffers. They must not
issue immediate-context calls.

D3D11 deferred-context command recording is a separate possibility, but no
stock FO4VR deferred-context ownership or command-list execution contract has
been recovered. It requires runtime/device capture before consideration.
Even if supported, command lists do not remove draw calls; they only move part
of driver recording to workers. Instancing and culling remain necessary.

## Ordering constraints

Depth-only opaque casters permit more reordering than color rendering, but the
following still constrain batching:

- alpha-tested coverage and texture state;
- two-sided/cull state;
- depth bias and slope bias;
- special shadow-only or clamped techniques;
- dynamic buffer updates and resource hazards;
- map/cascade viewport and atlas region;
- engine callbacks/frame stamps performed during pass preparation.

Opaque batching must retain a fallback sequence. Alpha-tested and special
casters stay in exact stock order until the profiler proves an equivalent
reorder key.

## Relationship to the two-ground-layer claim

Do not batch two terrain layers and call the result an optimization. First
capture their object identities and light-space depth contribution.

If the upper surface fully and conservatively covers the lower surface for a
shadow map, the lower draw should be rejected by the light-space occlusion
stage. If holes, cave entrances, creature emergence, or receivers below the
surface make it relevant, it must remain. This is a visibility decision, not a
batching rule.

## Runtime draw census

For every shadow draw, capture:

- light family, map, cascade, temporal partition, viewport, and atlas region;
- source object/form/cell identity where recoverable;
- mesh, material, pass, shader, texture, buffer, topology, and draw range;
- indexed/instanced counts;
- ordinary, `BSInstanceGroup`, type-`0x0F` `BSCombinedTriShape`,
  `BSMultiIndexTriShape`, and `BSLODMultiIndexTriShape` ownership;
- opaque, alpha-tested, skinned, terrain, precombined, actor, and special
  classification;
- CPU time in pass expansion and submission;
- CPU time and `powf` count in stock instance-record construction;
- exact instance-record elements consumed by each executing shadow shader;
- GPU primitives and depth samples;
- compatibility-signature hash.

Report:

- total draws and triangles per map;
- unique signatures;
- instances per compatible signature;
- theoretical draw count after exact instancing;
- state changes and redundant consecutive bindings;
- draws rejected by stock frustum, Umbra, new light-space occlusion, and block
  rejection independently.

## Validation

- compare stock and batched shadow-depth textures before filtering;
- compare final filtered shadow masks in both eyes;
- require identical alpha-tested silhouettes;
- test world-origin shifts, cell streaming, settlement edits, destruction,
  weather/time changes, and device reset;
- retain a per-signature fail-open stock fallback;
- reject any batch whose immutable references or generation snapshot become
  invalid before submission.

## Verdicts

| Claim | Verdict |
|---|---|
| Shadow pass expansion creates many per-output bucket records | `CONFIRMED` |
| Final immediate-context submission has one ordered owner | `CONFIRMED` |
| All surviving shadow draws can be merged | `DISPUTE` |
| Identical compatible BSLighting casters can use exact instancing | `DESIGN`; stock shader/data path confirmed, runtime signature census required |
| Compatible BSLighting casters require a new instanced shadow shader | `DISPUTE`; stock `BSInstanceGroup` already supplies one |
| Stock global group construction is safe for shadow-only batching | `DISPUTE`; it changes source flags and normal scene ownership |
| Stock auto-instancing already groups every repeated mesh | `DISPUTE`; it is restricted by geometry, property, texture, alpha, and feature key |
| Alpha-tested foliage is a safe first batch | `DISPUTE` |
| FO4VR contains a deferred-context constructor | `CONFIRMED`, dormant helper `0x141D99200` |
| Deferred contexts are already used by stock shadows | `DISPUTE` |
| Lower covered terrain should be hard-disabled | `DISPUTE` |

# Fallout 4 VR Alpha-Tested Shadow Casters

**Status:** admission and submission behavior recovered; runtime cost share
pending  
**Goal:** reduce alpha-tested shadow CPU/GPU cost without changing cutout
silhouettes, wind animation, stereo coverage, or shadow distance

## Why this class matters

Foliage, fences, grates, hair, and other cutout geometry can be expensive in a
shadow map because they retain:

- object/pass/draw CPU cost;
- pixel-shader and texture sampling during depth generation;
- poor coarse depth rejection where large transparent portions cover a mesh
  triangle;
- two-sided and deformation variants;
- repeated texture and sampler state changes.

The class must be measured separately from opaque casters. It is not a safe
static occluder class and cannot be replaced with its bounding box.

## Recovered admission source

The effective object gate remains `NiAVObject::ShadowCaster()`: app-culled bit
0 clear and inverted no-shadow bit 40 clear.

After that gate, the BSLighting shadow-pass generator reads the geometry's
`NiAlphaProperty`:

- FO4VR `BSLightingShaderProperty` shadow generator: `0x1427A3250`;
- flat generator: `0x1427CD790`;
- FO4VR geometry property pointer: geometry `+0x170`;
- flat geometry property pointer: geometry `+0x130`;
- `NiAlphaProperty::flags`: property `+0x28`;
- alpha-test enable: flag bit 9.

When bit 9 is set, both generators add technique bit `0x100` to the shadow
pass key.

This is independent evidence in flat and VR. The local `NiAlphaProperty`
layout also places `alphaTestRef` at `+0x2A`.

`BSShaderProperty::kAlphaTest` is not a sufficient runtime classifier for
shadow submission. The actual geometry `NiAlphaProperty`, its flags, reference
value, and final pass technique are authoritative.

## Submission behavior

The shadow pass proceeds through the same linked-pass, bucket, prepared-packet,
and ordered submission path as opaque geometry.

D3D initialization proves the final immediate-context methods:

- `DrawIndexed` at context vtable `+0x60`;
- `Draw` at `+0x68`;
- `DrawIndexedInstanced` at `+0xA0`;
- `DrawInstanced` at `+0xA8`.

Bulk prepared consumer `0x141D97AA0` already compares shader/resource state.
It still issues every surviving draw range through `0x141DA51E0`. Alpha-tested
draws therefore retain serial driver-call cost even when state sorting is good.

## Safe first optimizations

### 1. Remove depth-redundant casters before pass creation

An alpha-tested candidate can be rejected behind guaranteed opaque static
occluders when its complete conservative bound is depth-hidden. The alpha-tested
candidate is not used as an occluder.

This removes its CPU pass/draw work and all alpha texture sampling without
approximating the cutout.

### 2. Exact identical-state instancing

Repeated alpha-tested meshes can be instanced only when all relevant inputs
match:

- geometry buffers and draw range;
- shadow shader permutation;
- base/opacity texture and sampler;
- `NiAlphaProperty` flags, test function, and `alphaTestRef`;
- cull/two-sided state;
- wind/tree/deformation inputs;
- map/cascade/partition and viewport;
- every non-transform per-draw constant.

Only transform and explicitly instance-safe data can vary. Unknown state splits
the batch.

This preserves the exact alpha shader and texture test while reducing draw
submission.

### 3. Fused cascade pass discovery

Load the alpha pass descriptor once during the fused object classifier and emit
an output mask. This removes repeated linked-list and state-key work without
altering the final alpha draw.

### 4. Frame-local descriptor reuse

Cache the current frame's pass, alpha-property identity, texture, sampler, and
state key. Do not retain pass pointers across frames without observing the
property clear routine and lifetime generations.

## Later experimental optimizations

### Coverage geometry or opacity micromaps

A conservative cutout proxy can reduce transparent pixel work, but it must
reproduce all relevant texture mips, cutoff functions, UV animation, wind, and
silhouette behavior. A proxy that fills transparent holes changes shadows.

This is not a first-stage optimization. If investigated, it requires exact
depth-image equivalence and must fail open for animated or changing alpha.

### Homogeneous indirect batches

D3D11 indirect draws can help only after many instances share one complete
alpha state. It does not provide a heterogeneous bindless foliage stream.

### Alpha-to-coverage or lower cutoff precision

These change shadow silhouettes and are rejected by the quality invariant.

## Rejected shortcuts

- treating alpha-tested triangles as opaque occluder coverage;
- disabling distant foliage shadows;
- changing `alphaTestRef`;
- sharing batches across different opacity textures or samplers;
- dropping two-sided or wind/deformation state;
- using shader-property `kAlphaTest` as the only classifier;
- replacing alpha testing with blending or alpha-to-coverage;
- reducing shadow map resolution to hide alpha cost.

## Required profiler fields

For every alpha-tested shadow pass/draw:

- object, geometry, property, material, and `NiAlphaProperty` identity;
- full NiAVObject and shader-property flags;
- `NiAlphaProperty` flags and `alphaTestRef`;
- test function, blend state, two-sided/cull state;
- opacity/base texture and sampler identity;
- tree, grass, wind, skinning, and deformation classification;
- cascade, partition, map, viewport, and target slice;
- pass technique/category and packet state key;
- final Draw method, indices/vertices, and instances;
- CPU pass-generation and submission time;
- asynchronous GPU time and pipeline statistics;
- repeated exact-state signature population.

Report:

- alpha-tested draws and triangles per shadow family;
- percentage of all shadow draws and submission time;
- texture/sampler state changes;
- exact compatible instances per state key;
- theoretical draw count after exact instancing;
- alpha candidates rejected behind guaranteed opaque proxies;
- GPU time removed versus classification/grid cost.

## Validation

- compare stock and optimized shadow depth before filtering;
- compare final shadow masks in both eyes;
- require exact cutout silhouettes at near and far cascades;
- test fences, grates, foliage, tree wind, hair, rapid HMD motion, sun motion,
  weather, and cell transitions;
- retain per-signature stock fallback;
- reject any stale alpha property, texture, sampler, transform, or deformation
  generation.

## Verdicts

| Claim | Verdict |
|---|---|
| Shadow alpha-test admission uses `NiAlphaProperty` bit 9 | `CONFIRMED` in flat and VR |
| Alpha-test shadow technique adds bit `0x100` | `CONFIRMED` in flat and VR |
| Shader-property `kAlphaTest` alone is authoritative | `DISPUTE` |
| Alpha-tested geometry is a safe opaque occluder | `DISPUTE` |
| Exact identical-state alpha instancing can preserve quality | `DESIGN`, runtime signature proof required |
| Stock bulk sorting eliminates alpha draw calls | `DISPUTE` |
| Changing cutoff or alpha method is quality-neutral | `DISPUTE` |

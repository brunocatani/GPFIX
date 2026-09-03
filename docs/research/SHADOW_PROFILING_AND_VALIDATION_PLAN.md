# Fallout 4 VR Shadow Profiling and Validation Plan

**Status:** design only; no hooks are implemented

## Purpose

Measure the recovered CPU and GPU boundaries before an overhaul. Frame rate
alone cannot distinguish serial object traversal, PPL wait, submission-thread
pressure, draw count, or GPU raster cost.

## CPU instrumentation boundaries

| Boundary | Address | Measurements |
|---|---:|---|
| Frame shadow coordinator | `0x142846D60` | total shadow CPU time per frame |
| Directional cascade producer | `0x14290DBD0` | matrix/setup time, active mask, cascade count |
| Directional collection | `0x14290D640` | total time, selected cascades, accumulator path count |
| Generic scene-block collection | `0x141D4CF30` | serial traversal/capture time, blocks, objects visited, accepted jobs |
| Inner block traversal A | `0x141D4F0E0` | blocks and objects by collection type |
| Inner block traversal B | `0x141D4F490` | blocks and objects by collection type |
| Local/focus collection | `0x142931660` | light family, entry count, portal list count, accepted objects |
| Parabolic local-light culling | `0x142915FA0` | light count, one/two-map mode, scene source, culling time |
| Precomputed shadow query | `0x14277D010` | candidate/result counts, five-slice work balance, query time, wait time |
| Shadow result processor | `0x14277EFD0` | results, dedup wins, lock attempts, contention, spin/Sleep fallbacks |
| Object-to-cascade mask | `0x1428E9C30` | candidates and cascade-bit population |
| Packed cascade materializer | `0x1427E0760` | object-cascade pairs, lock attempts/contention, records per output |
| Packed context writer | `0x141D4F840` | object RTTI, packed classification flags, bounds, lane and cascade |
| Shadow caster/pass admission | `0x14281C730` | geometry/group/property identity, 64-bit property flags, returned passes, pass types and buckets |
| Shadow task enqueue | `0x1428BC4B0` | maps queued, enqueue time, queue depth |
| PPL task preparation | `0x1428AACB0` | work count, worker time, future wait time |
| Accumulation job capture | `0x1428758C0` | jobs captured, capture-array growth, duplicate object identities |
| Four-way accumulation dispatch | `0x142875600` | worker imbalance, coordinator participation, wait time |
| Accumulation worker | `0x142875A70` | jobs and time by each of four participants |
| Accumulation merge | `0x142875BA0` | merge records and elapsed time |
| Submission-thread drain | `0x1428C97F0` | callables, execution time, idle/wait time, maximum queue depth |
| Shadow task execution | `0x1428CB530` | map draw time and prepared-node count |
| Common map renderer | `0x142931940` | light family, target ID, slice, entry viewport, render time |
| Shadow-scoped D3D draws | immediate context `0x146235AB0`, vtable `+0x60/+0x68/+0xA0/+0xA8` | exact `DrawIndexed`, `Draw`, `DrawIndexedInstanced`, and `DrawInstanced` calls and arguments |

Instrumentation must aggregate in memory and emit a bounded summary at a low
frequency. It must not log per object, allocate in the traversal loop, or
perform file I/O in a renderer callback.

## Identity and equivalence capture

Before traversal fusion, capture a stable identifier for every accepted object
in original order for:

- every selected cascade;
- directional mode-2 deferred and mode-1 normal partitions separately;
- focus/frustum/parabolic entries separately;
- both VR rendering modes that select the one- or two-accumulator branch.

The first experimental fused traversal is accepted only if its object identity
and order are exactly equal to stock for every output. Hash equality is useful
for normal runs, but a mismatch build must retain the first bounded set of
object-index differences for diagnosis.

The first capture must also classify every accepted object with the contract in
`SHADOW_CASTER_ADMISSION.md`:

- ordinary geometry versus `BSInstanceGroup`;
- geometry RTTI, shader-property RTTI, material type, and full property flags;
- actual geometry `NiAlphaProperty` identity, flags, test function,
  `alphaTestRef`, opacity texture, and sampler;
- landscape, LOD landscape, LOD object, precombined, static, dynamic, skinned,
  alpha-tested, and effect-family classifications;
- stable form/reference, root/node, and mesh identity when recoverable through
  valid engine ownership;
- world bound, conservative AABB, and object-to-cascade mask;
- pass count, pass type, technique, bucket, final draw count, triangle count,
  and instance count.

This capture must report suspected duplicates as grouped aggregates. It must
not synchronously log each object from the render callback.

## Phase 0 read-only profiler

The minimum profiler does not reject, reorder, or replace any object. It uses
fixed-capacity thread-local counters and bounded identity samples, then merges
them after the shadow frame boundary.

Required reports:

1. time and counts at every visibility, materialization, accumulation, and
   submission boundary in the CPU table;
2. candidate-to-cascade-mask population histogram;
3. objects and passes by shader/property family and effective flags;
4. `BSInstanceGroup` group count, logical instance count, returned pass count,
   and final draw count;
5. duplicate normalized mesh/material keys within each cascade and temporal
   partition;
6. overlapping light-space rectangles and conservative depth intervals for
   suspected ground pairs;
7. directional map clear/copy logical bytes and asynchronous GPU time;
8. per-map draw, triangle, alpha-tested draw, and GPU timestamp totals.

The profiler must expose a clean stock/pass-through switch. Its disabled state
must perform no hooks in the hot path beyond the unavoidable detour, and the
enabled state must have bounded memory and bounded merge cost.

## GPU instrumentation

Use asynchronous D3D11 timestamp and disjoint queries around whole shadow-map
families, not a blocking query after every draw:

- directional depth generation;
- focus-shadow generation;
- local frustum/parabolic generation;
- map copy/resolve/filter stages;
- final directional and local shadow sampling in deferred lighting.

Also count:

- maps and layers updated;
- clears, copies, resolves, and render-target changes;
- draws, indexed primitives, and alpha-tested draws;
- shadow pixels from map dimensions and active viewport;
- comparison-sampler taps from the active shader permutation.
- full-subresource depth clears through `ID3D11DeviceContext::ClearDepthStencilView`,
  including DSV texture identity, dimensions, format, array slice, flags, and
  the current shadow family;
- `BSImagespaceShaderCopyShadowMapToArray` executions, source identity, target
  slice, and associated clear;
- queued directional `0xF -> 0xE` depth copies through `0x141DBAC50`, with
  cascade, update interval, swap flag, dimensions, logical bytes, CPU driver
  time, and asynchronous GPU time;
- interval-start clears of in-progress directional target `0x10`, separated
  from frustum/parabolic target-7 clears;
- hull/domain shader identity, input patches, and generated primitives;
- shadow draws rejected by block bounds, receiver influence, cascade bounds,
  and light-space occlusion;
- opaque, alpha-tested, terrain-layer, actor, and static/precombined caster
  classes separately.

Read query results several frames later. Never stall the render thread waiting
for a fresh query.

## Controlled settings matrix

Each scene is captured with only one dimension changed at a time:

| Dimension | Test values/policy |
|---|---|
| Directional distance | current low, medium, high production values |
| Cascade count | stock count and any already-supported extended count |
| Resolution | stock tiers without changing distance |
| Focus shadows | off, one, production maximum |
| Local shadowed lights | controlled cells with low and high counts |
| Directional update phase | update-due mode 2, non-update mode 3, and pre-update copy/swap frame |
| Orthographic filter | values 0 through 5; record feature bit and exact DXBC identity |
| Local filter | values 0 through 3; record feature bit and exact DXBC identity |

Do not combine distance and resolution changes in one result. Distance changes
CPU object count and GPU draw/raster coverage; resolution primarily changes GPU
pixel and bandwidth cost.

## Scene suite

- dense downtown exterior;
- open rural exterior with long shadow distance;
- dense interior with several shadowed local lights;
- combat with animated actors and particles;
- settlement with movable and newly placed objects;
- rapid HMD rotation and locomotion;
- time-of-day and weather transition;
- cell attach/detach and fast travel.

## Success criteria

An optimization is production-ready only when:

- stock and optimized accepted-object lists are equivalent, unless the design
  intentionally replaces them with a separately approved representation;
- both eyes have equivalent shadow coverage and no new mismatch;
- no shadow freezes, stale casters, missing alpha-tested geometry, or cell-load
  artifacts occur;
- CPU gains are measured at the recovered bottleneck rather than inferred from
  average FPS;
- GPU time does not regress outside the approved tolerance;
- resource lifetime and device-reset behavior are correct;
- the stock path remains a clean runtime A/B fallback during development.

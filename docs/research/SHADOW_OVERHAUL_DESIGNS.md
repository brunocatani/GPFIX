# Fallout 4 VR Shadow Overhaul Designs

**Status:** candidate registry only; no design is approved or implemented

## Evaluation rules

Every proposal must preserve visual fidelity unless the user explicitly
approves a stated tradeoff. A proposal is not accepted because it sounds
plausible; it must name the verified bottleneck, ownership boundary,
invalidation model, failure behavior, and validation method.

Lowering distance, resolution, cascade count, filter quality, or caster
coverage is outside the requested optimization target. The first target is
stock-equivalent output with substantially lower CPU frame time on modern
high-core systems. Quality increases can then consume only measured headroom.

## Candidate registry

| Candidate | Potential benefit | Main unknown | Fidelity risk | Status |
|---|---|---|---|---|
| Conservative block/cascade light-space culling | reject irrelevant blocks and objects before job capture | block bounds and exact receiver influence | none with conservative intersection | highest-priority research |
| Light-space Hi-Z occlusion | remove draws whose shadow depth can never win | safe dynamic/alpha-tested history and D3D11 integration | missing casters if non-conservative | high-priority research |
| Static shadow batching/instancing | reduce CPU draw submission after culling | compatible geometry/material group ownership | none if pass semantics remain exact | high-priority research |
| Shadow-texel adaptive tessellation | reduce sub-texel generated primitives while preserving displaced depth | actual HS/DS share of shadow GPU cost | silhouette/cracks if error metric is wrong | runtime census required |
| Single directional traversal with explicit temporal partition | avoid the confirmed consecutive `+0x50`/`+0x58` scene walk | exact mode-2 classifier equivalence and stable list order | none if both stock partitions remain bit-equivalent | highest-priority research |
| One scene walk that classifies casters into all cascades | remove repeated block/object traversal for every cascade | availability of all entry frusta and deterministic accumulator merge | none if stock per-cascade predicates are reused exactly | highest-priority research |
| Exact directional composition without full-slice copy | remove the confirmed completed-primary `0xF` to composite `0xE` copy | whether dual-map comparison or generation-aware composite reuse is cheaper than hardware copy | wrong depth union or extra PCF cost if representation differs | high-priority GPU measurement |
| Split each shadow map's render nodes across the existing PPL partitioner | obtain intra-map CPU parallelism in dense scenes | accumulator/node mutation and ordering contracts | none if merge order is deterministic | high-priority research |
| Multi-producer command recording with ordered single-thread submission | move driver command recording from the submission critical path | private renderer state, dynamic uploads, and measured driver command-list support | none if command order/state is exact | dormant constructor confirmed; benchmark after draw reduction |
| Coarse dynamic-registry scan ranges | widen the separate three-worker dynamic caster scan and remove atomic claim traffic | stable handle snapshot and output-order contract | none with retained identity/order | high-priority incremental design |
| Parallel per-frustum caster visibility | distribute dense-scene CPU work | engine data thread safety | none if results are deterministic | research |
| Parallel render-pass construction | distribute draw-list creation | accumulator and allocator ownership | none if ordering is restored | research |
| Static-caster cache with dirty invalidation | avoid repeated traversal | complete invalidation sources | stale/missing shadows if wrong | research |
| Local-light temporal reuse | avoid unchanged maps | moving caster/light detection | stale shadows if wrong | research |
| Directional-cascade selective updates | reduce repeated distant work | cascade stabilization and camera rules | temporal lag if wrong | research |
| Better light/caster culling | remove invisible work | current culling gaps | missing shadows if over-aggressive | research |
| Shadow resource pooling/atlas repair | reduce allocation/state overhead | current resource lifecycle | none if layout preserved | research |
| GPU-driven caster culling | large CPU reduction | engine geometry metadata and D3D11 limits | ordering/compatibility | research |
| Indirect or instanced shadow submission | reduce draw overhead | shader/material permutation compatibility | material errors | research |
| Alpha-tested foliage specialization | reduce downtown/vegetation raster cost | actual foliage share of bottleneck | aliasing or missing cutouts | research |
| Re-enable verified tiled deferred lighting | reduce per-pixel local-light and shadow sampling in many-light scenes | VR stereo tile/list correctness and measured crossover | eye leakage or missing lights if contracts are wrong | high-priority GPU measurement |

## Design details from recovered bottlenecks

### A. Multi-cascade and temporal-partition traversal fusion

Current invariant:

```text
for each selected cascade
    if scheduled update: traverse and build the primary deferred partition
    traverse again and build the secondary normal partition
```

Proposed invariant-preserving decomposition:

```text
snapshot selected cascade/update predicates
traverse each scene block once
for each object
    evaluate the original mode-2 routing predicate when required
    append the object to the primary-deferred or secondary-normal list
merge each output list in original scene order
feed each stock accumulator
```

The saving is repeated container traversal, repeated object fetches, repeated
type/flag checks, transient shared-bit mutation, and repeated virtual
dispatch. The exact routing and frustum tests remain. A later multi-cascade
extension can evaluate every selected cascade during the same object walk.

With three cascades and a three-frame directional update delay, the recovered
path performs 12 outer scene walks over three frames. Temporal-partition fusion
alone reduces that to nine. Full all-cascade fusion reduces it to three while
still executing the required cascade predicates. These are scene-walk counts,
not complete-frame speedup estimates.

Safety requirements:

- retain object lifetime for the complete preparation phase;
- do not call the non-thread-safe accumulator from workers;
- preserve the original block and object order at merge;
- preserve special object-type and portal behavior in
  `0x141D4F0E0`/`0x141D4F490`;
- compare accepted object identities and order against stock before rendering;
- fail closed to the stock path on any unsupported collection or predicate.

### B. Parallel read-only classification with deterministic merge

The recovered serial loop has natural block boundaries. Workers can process
disjoint immutable block snapshots and write only to thread-local vectors.
The coordinator then merges by original block index and object index and calls
the stock accumulator on one thread. This avoids concurrent mutation of
`BSShaderAccumulator`, renderer globals, TLS state, and D3D11 state.

Parallelizing the existing loop in place is unsafe because it writes through
accumulator virtual function `+0x160`, uses renderer TLS at `+0x1538`, and has
special sequence-dependent grouping logic. The production design needs a
separate classification result, not locks around the stock callback.

### C. Exact unchanged-map reuse

Before broader temporal caching, a safe first reuse layer can skip a map only
when all exact inputs are unchanged:

- camera/light-space matrix and viewport crop;
- shadow resolution and filter mode;
- selected light and shadow flags;
- caster-set identity and ordering;
- transforms, skin/animation state, alpha/material state, and visibility of
  every accepted caster;
- cell/portal topology and world-origin state.

The engine's texel snapping can make cascade matrices identical across some
frames. Those frames are candidates for exact reuse. A matrix-only cache is
not sufficient because moving or animated casters can change while the matrix
is stable.

### D. Static/dynamic depth composition

Render static casters only when their dirty generation changes. For each
active map, copy or retain the cached static depth, then render dynamic casters
on top with the stock depth comparison. This can remove most building and
world-geometry draws in dense areas without lowering resolution or distance.

Required invalidators include cell attach/detach, reference enable/disable,
transform changes, destructible state, material/alpha changes, settlement
edits, precombined/previs changes, world-origin shifts, light direction,
cascade matrix/crop, and device/resource recreation. Until every invalidator
has an owner, this remains a later design because a missed invalidation creates
stale or absent shadows.

### E. Submission optimization constraints

The single `RenderSubmissionThread` is a confirmed serialized boundary, but
it owns ordered renderer callables and the D3D11 immediate-context contract.
Creating several threads that call the immediate context is not a valid fix.
Safe options are:

- reduce the number of submitted draws through traversal fusion, reuse, and
  batching;
- prepare immutable pass data in parallel before the submission queue;
- investigate D3D11 deferred-context command lists only after every captured
  renderer state dependency is mapped.

Deferred contexts are a high-risk second-stage option. Bethesda's global
renderer state and driver command-list overhead can erase the gain.

VR does contain a dormant constructor at `0x141D99200` that allocates a
`0x2FA0` renderer-state mirror and can call `CreateDeferredContext`. The stock
shadow path does not use it. Context switch `0x141D993D0` writes process-global
active renderer and D3D context pointers, so it cannot be called concurrently
by recording workers. See `SHADOW_D3D11_COMMAND_RECORDING.md` for the required
private-state design and SDK-verified method offsets.

### F. Directional temporal-copy reduction

The queued VR directional path owns three depth roles:

- `0x10`: in-progress primary map built across the update interval;
- `0xF`: completed primary map after interval rotation;
- `0xE`: composite map rebuilt from completed primary plus the current
  secondary partition.

Callable `0x1429327C0` performs a complete same-slice `0xF -> 0xE` depth copy
through `0x141DBAC50` before rendering the secondary partition into `0xE`.
With the selected MO2 `Test` profile configured for 8192 shadow resolution,
one D16 copy has 256 MiB of logical source-plus-destination area per cascade.
Four copied cascades represent 1 GiB of logical copy area per frame. These are
not measured DRAM bytes; compression and hardware copy behavior must be timed.

No-quality-loss candidates are:

1. generation-aware reuse of an already valid composite when neither primary
   nor secondary inputs changed;
2. separate primary and secondary sampleable maps with an exact reconstruction
   of the stock nearest-depth/PCF result;
3. an exact composition representation benchmarked against the stock hardware
   copy and secondary raster.

Directly aliasing the three targets is rejected. Re-rendering the complete
primary partition every frame is also rejected because it destroys the
existing temporal work saving. The first implementation decision must follow
GPU timestamps, copy counts, and exact image comparisons.

## Ranked recommendations

### Current research priority

1. Add measurement hooks at the already recovered boundaries. Count and time
   maps, cascades, render nodes, preparation futures, queue wait, and submission
   callables. This distinguishes selection, preparation, and submission without
   changing output.
2. Measure directional `+0x50` mode-2 deferred work and `+0x58` mode-1 normal
   work independently. Replace their repeated traversal with one explicit
   stable partition only after identity/order equivalence is proved. Do not
   alias the accumulator pointers.
3. Measure the complete `0xF -> 0xE` depth copy independently at production
   resolution. If material, prototype generation-aware composite reuse before
   changing the two-map sampling representation.
4. Change shadow work decomposition, not global renderer ownership: expose the
   shadow accumulator's independent render nodes to the existing PPL
   partitioner, then merge in the exact original order before submission.
5. Replace the second three-worker pool's one-object dynamic-registry claims
   with coarse stable ranges while retaining its overlap with coordinator
   static-list materialization.
6. Add static/dynamic invalidation and map reuse only after movement, cell,
   light, weather, time-of-day, animation, and material invalidators are fully
   recovered. It can produce a larger gain than threading, but stale shadows
   are a severe correctness failure.
7. Reduce serial submission cost by batching compatible depth passes and state
   changes. Do not attempt concurrent calls on the D3D11 immediate context.
8. If submission remains CPU-limited, benchmark one private deferred context
   per worker and execute completed lists in stock order on the existing
   submission owner.

Four-cascade expansion is not a performance fix. The local Community Shaders
reference renders all four cascades every frame and has no adaptive controller.
It replaces the stock dormant rotation masks `0x3,0x5,0x3,0x9` with `0xF`.
With four valid cascades, this raises cascade updates from two per frame to
four. It is a quality feature that increases work unless paired with proven
reuse, fused traversal, or an explicitly approved temporal schedule.

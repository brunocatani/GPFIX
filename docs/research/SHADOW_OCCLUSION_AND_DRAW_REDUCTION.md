# Fallout 4 VR Shadow Occlusion and Draw Reduction

**Status:** active research; ground-layer claim is not yet verified  
**Goal:** remove provably irrelevant shadow work without changing any visible
shadow, caster, receiver, distance, map resolution, or filter

## Why occlusion is high leverage

An object accepted by the current shadow path creates cost at several stages:

1. scene-block traversal and visibility/classification;
2. accepted-object job capture;
3. accumulator and material/pass generation;
4. serial merge;
5. draw submission on the single submission thread;
6. vertex, alpha-test, tessellation, and depth raster work on the GPU.

Conservative rejection before job capture removes work from every later stage.
This is more valuable than rejecting fragments only through the GPU depth
test, because the CPU draw and pass still exist in that case.

## Existing engine evidence

FO4VR contains several visibility systems:

- `bEnableBoundingVolumeOcclusion:General`;
- `bUseMultibounds:General`;
- `bDoMultithreadedVisQuery:General`;
- `BSOcclusionShape`, `BSOcclusionBox`, and `BSOcclusionPlane`;
- `BSMultiBound` and `BSMultiBoundRoom` families;
- `BSPrecomputedVisibility::MultiCellVisibilityData`;
- RTTI for a `ShadowSplitJob` nested inside
  `MultiCellVisibilityData::DoQuery`;
- debug names `VisibilityQuery`, `VisibilityShadowQuery`, and
  `VisibilityRainQuery`.

This proves that Bethesda designed a shadow-specific precomputed-visibility
query path. It does not yet prove that every directional/local shadow build
uses it, that its result reaches the recovered scene-block traversal, or that
it handles exterior terrain layers effectively.

### Recovered `VisibilityShadowQuery` execution

The main query implementation is `0x14277D010`. Its constructor/owner setup is
`0x14277BE20`.

`0x14277BE20` constructs separate worker pools named by engine debug strings:

| Pool | Owner offset | Concurrency evidence |
|---|---:|---|
| `VisibilityQuery` | `+0x48` | worker count from global `0x14391985C` |
| `VisibilityShadowQuery` | `+0x60` | hard-coded pool parameters `5, 5` |
| `VisibilityRainQuery` | `+0x68` | hard-coded pool parameters `5, 5` |
| Shadow split result jobs | `+0x170` | hard-coded `5` workers and capacity `0x100` |

`0x14277D010` maintains exactly five shadow-result slices. For each slice:

- when the result count is at most `256`, it creates one `ShadowSplitJob`;
- for larger results, it divides the slice into five chunks;
- it can therefore enqueue up to 25 result-processing jobs;
- it starts the `+0x170` pool and waits for completion.

`ShadowSplitJob` uses vtable `0x1430A3B78`. Its execution method at
`0x142781090` calls `0x14277EFD0`.

`0x14277EFD0` maps query-result indices back to game objects and appends newly
visible shadow entries. Before each object, it protects a shared visibility
bitset at owner `+0x70` with an owner-thread/reentrant spinlock at `+0x178` and
`+0x17C`. Contending workers spin up to 10,000 iterations and then call
`Sleep`. This per-object shared lock limits scaling even though result chunks
run on five workers.

The engine therefore has real precomputed shadow occlusion, but it is constrained
by fixed five-worker pools, five result slices, and a shared per-object lock.
It is not a modern high-core visibility pipeline.

Candidate processor `0x142780D40` has an additional compiled control at
`0x1439198E0`, whose current executable value is `1`. When clear, accepted
candidates are consumed directly. When set, it builds an aligned query input,
calls spatial query `0x1428ED5F0`, and consumes only the returned indices before
setting the same object state. Thus the shipped VR executable already enables
this intermediate spatial filtering path. Turning on an INI flag cannot add a
missing second copy of it. The remaining limits are result quality, fixed
width, shared locks, later cascade materialization, and lack of conservative
light-space depth occlusion.

The full result processor confirms that the protected operation is a bit
test-and-set on the shared bitset at owner `+0x70`. For result object index
`i`, it reads word `i >> 5`, tests bit `i & 31`, and sets that bit when clear.
Only the thread that observes the old bit clear maps the query index back to an
object and appends the result. The current implementation obtains the thread
ID and enters the reentrant lock for every result solely to serialize this
deduplication decision.

Two exact replacements are available:

1. A 32-bit atomic fetch-or on the aligned bitset word. The returned old value
   determines whether the worker owns the append. This removes thread-ID,
   reentrancy, spin, and `Sleep` overhead while preserving the one-winner
   contract.
2. Private worker bitsets and result shards, followed by an ordered union and
   stable append. This removes hot-word contention and is the better wider-pool
   design, but it requires a deterministic merge that reproduces the stock
   result identity set and the required result order.

The atomic fetch-or is the smallest safe first implementation. The sharded
design is the scalable end state for 16- or 32-thread CPUs.

The atomic replacement is safe only for this deduplication lock because
`0x14277EFD0` releases it before resolving and processing the winning object.
The later materialization remains separately synchronized.

### Per-cascade materialization locks

Winning objects reach `0x1427E0760`. For every selected bit in the recovered
object-to-cascade mask, this function:

1. selects one shared `0x180` cascade context;
2. obtains the current thread ID;
3. acquires that context's reentrant spin lock;
4. spins and eventually calls `Sleep` under contention;
5. calls packed materializer `0x141D4F840` while holding the lock;
6. releases the lock and repeats for the next selected cascade.

An object that intersects three cascades can therefore pay three additional
lock acquisitions after the global deduplication claim. Replacing only the
first lock or widening only the five-worker pool can move contention into
these per-cascade locks.

The scalable replacement is one private output shard per stable result job and
cascade. Each job applies the stock AABB/cascade mask and writes only to its
private pages. After all jobs complete, the coordinator prefix-merges shards
by original result slice, chunk, candidate, and cascade order into the stock
contexts. This removes both lock families while preserving the accepted
identity set and a deterministic presentation order.

Stock lock acquisition makes equal-key append order scheduler-dependent. The
replacement must validate final pass/draw identities and depth images, rather
than demand byte-identical incidental ordering that stock does not guarantee.
The later stable pass comparator and full-tie behavior remain unchanged after
the deterministic merge.

The current local `Fallout4VR.exe` image initializes the multithreaded
visibility-query flag at RVA `0x39198E0` to `1`. It initializes the general
visibility worker-count global at RVA `0x391985C` to `4`. The active `Test`
profile does not override `bDoMultithreadedVisQuery`, so this local runtime is
not intentionally disabling the available path. Shadow and rain query pools
remain separately hard-coded to five workers.

Flat Fallout 4 independently constructs `VisibilityQuery` with four workers
and `VisibilityShadowQuery` with five workers at `0x1427AD730`. It also stores
five shadow-result slices. This confirms that the five-way limit predates the
VR port.

The recovered directional and local collection path still walks large scene
containers in `0x141D4CF30`, `0x141D4F0E0`, and `0x141D4F490`. These loops
consume existing flags and special object types before accepted-object capture,
but no hierarchical light-space depth-occlusion test is visible in the
recovered inner path.

Candidate-bound processing at `0x142781180` computes object bounds through
`0x14277F9A0` and queries the precomputed visibility backend at `0x1428F1000`.
According to the query result and query-parameter flags, it can set object flag
`0x40000000000`, invoke the secondary visibility action at `0x1427E0A10`, or
append the object and its bounds to visible-result arrays. This is a
bounding-volume/precomputed visibility stage, not a current-frame
light-space depth hierarchy.

### `bAsyncDynShadows` does not make shadow rendering asynchronous

The executable contains setting string `bAsyncDynShadows:Umbra`. The nearby
runtime byte at `0x1439198E0` is read only by candidate processor
`0x142780D40` in the recovered query graph and is initialized to `1` in the
local image. The string-to-byte registration pointer is not yet recovered, so
the exact setting association is `PARTIAL`; the byte's behavior is
`CONFIRMED`.

When the byte is zero, `0x142780D40` walks its complete candidate pointer list
and directly applies the requested object actions. When it is nonzero, the
function:

1. creates a temporary query/result container;
2. calls Umbra/precomputed query function `0x1428ED5F0` with the candidate
   bounds and query state;
3. receives a list of candidate indices;
4. applies object flag `0x40000000000` and/or action `0x1427E0A10` only to
   returned indices.

This setting enables asynchronous/query-backed dynamic-shadow candidate
selection. It does not parallelize shadow-map traversal, accumulator merge, or
D3D submission. It also does not supply current-frame light-space depth
occlusion. Enabling it is useful, but it is not the requested high-core shadow
overhaul.

### Exact Umbra candidate contract

Query function `0x1428ED5F0` receives an array of `0x10` byte candidate
records. Each record is passed as four floats; its fourth float is supplied as
a radius/extent to the deeper visibility test. For every candidate, it:

1. maps the candidate position into an Umbra tome/cell through
   `0x14295CD40`;
2. accepts the candidate conservatively when no valid cell can be found;
3. otherwise calls graph/visibility traversal `0x1429650D0` with the cell,
   candidate record, radius, query context, and exclusion bitset;
4. appends the original candidate index when the traversal reports possible
   visibility;
5. returns explicit status for missing data, invalid input, or output
   overflow.

`0x1429650D0` walks precomputed tome/cell object records and portal-linked
regions. It maintains visited-object bitsets, rejects record flags, optionally
tests candidate bounds through `0x142967590`, and traverses linked cells until
visibility is found or the search is exhausted.

This is genuine occlusion-aware precomputed visibility, not a simple camera
distance test. Its limitations for the overhaul are now precise:

- it depends on baked tome/cell/portal data;
- candidates outside mapped cells are accepted conservatively;
- dynamic occluder changes are not a current-frame depth hierarchy;
- it returns a flat index list and discards the spatial hierarchy before later
  shadow scene traversal;
- its result processing is fixed-width and lock-contended;
- it cannot prove that a caster's depth loses to a nearer caster in a specific
  directional cascade or local shadow map.

The new light-space occlusion stage should consume this result as an upstream
candidate reduction. It should not replace or duplicate Umbra portal/tome
visibility.

### Shared cascade query boundary

Directional setup `0x142842E60` passes all selected cascade cameras and the
complete cascade mask to one `0x14277D010` call. It allocates one `0x180`
culling context per cascade, but the Umbra query owner is shared. This is the
correct integration point for a persistent object-to-cascade mask and later
light-space rejection.

Do not run a new Umbra query per cascade. Preserve its shared result and add
the missing light-space depth test before separate pass lists are expanded.

Stock split helper `0x1428E9C30` already computes one object AABB intersection
mask across the active split/cascade volumes. `0x1427E0760` then materializes
the object only into selected intersecting contexts. This is geometric volume
rejection, not light-space depth occlusion. Reuse its mask and add only the
missing guaranteed-depth test.

## Camera occlusion is not sufficient for shadows

An object hidden from the eye can cast a visible shadow around an occluder.
Therefore this rule is invalid:

```text
camera cannot see caster -> skip caster shadow draw
```

A no-quality-loss rejection must instead prove that the caster cannot change
any shadow-map depth sampled by a visible receiver.

## Safe conservative rejection families

### 1. Receiver-influence volume

Build a conservative world-space volume from visible shadow receivers, then
extrude it opposite the directional light within the active shadow range. A
caster whose bounds do not intersect that extruded volume cannot shadow any
included receiver.

For directional light direction `L` and receiver region `R`, the candidate
caster volume is conceptually:

```text
C = union(R - t * L), 0 <= t <= maximumCasterDistance
```

This must use the full stereo receiver union, cascade overlap, off-screen
receiver guard band, and the stock shadow distance. A camera-frustum-only
volume is too small because nearby off-screen receivers can contribute at the
edge of either eye.

### 2. Existing per-cascade light-space bounds

Stock `0x1428E9C30` tests an object AABB against all active split volumes and
emits a bitmask. `0x1427E0760` materializes the object only into selected
intersecting cascade contexts.

The overhaul should preserve and reuse that mask. Additional cheap rejection
is justified only for a condition not represented by the stock volume test,
such as receiver-depth interval or guaranteed light-space occlusion.

### 3. Block-level rejection before object traversal

The existing container walk is pointer-heavy and memory-bandwidth sensitive.
Store or recover a conservative bound for each scene block. If a block misses
all active output volumes, skip its complete object array.

This reduces CPU/RAM traffic even when no object would later pass. The block
bound must be invalidated when contained objects move outside it or the block
composition changes.

### 4. Light-space hierarchical-Z caster occlusion

An object completely hidden from the light by already accepted nearer
occluders cannot alter shadow-map depth. A conservative light-space Hi-Z test
can therefore remove its draw.

Requirements:

- use caster bounds expanded for animation/displacement uncertainty;
- use the closest possible object depth for the test;
- reject only when every covered Hi-Z tile proves nearer occlusion;
- handle alpha-tested and non-occluding materials separately;
- never use a stale depth hierarchy for newly exposed dynamic geometry without
  a conservative visibility history rule;
- preserve near-plane and cascade-overlap behavior.

This can run on the CPU with a coarse software occluder buffer or on the GPU.
The CPU version consumes CPU time but can remove submission work. The GPU
version avoids CPU testing but D3D11 makes heterogeneous GPU-driven draw
submission difficult; readback must not stall the frame.

### 5. Static occluder/precombined shadow groups

Large opaque buildings, terrain, and precombined geometry can be represented
by conservative static occluder bounds or coarse depth proxies. Test smaller
static casters behind them before creating draw passes.

This is especially relevant to dense exteriors. It must not use materials
marked non-occluder, alpha-tested foliage/fences, destructible state, or doors
as permanent occluders unless their dynamic state is tracked.

## Two-ground-layer hypothesis

The vanilla asset audit in `SHADOW_BURROW_GROUND_ASSET_AUDIT.md` confirms that
molerat and mirelurk ambush furniture contain two overlapping ground-like
surfaces. It also finds that Bethesda clears embedded `Cast_Shadows` on the
animated rolling/slide surface and sets it only on the stable dirt mound.
Thus the asset mechanism is confirmed, but the claim that both vanilla-authored
burrow surfaces are intended to cast shadows is disputed.

The required capture is:

- accepted caster object identity, form/reference identity, geometry pointer,
  material, world bounds, and draw/pass identity;
- per-cascade light-space bounds and depth interval;
- whether both alleged layers produce shadow passes in the same frame;
- whether the lower layer contributes any winning depth sample in the shadow
  map;
- whether burrow events, holes, interiors, or terrain transitions can expose
  it to the light.

Runtime capture is still required because effective `NiAVObject` caster state,
external material overrides, and mods can differ from embedded NIF flags. If
the lower layer is always fully occluded from the light in a given region,
light-space occlusion rejects it naturally. A hard-coded “second ground layer”
material or node exclusion is unsafe because that layer can become relevant in
other cells or gameplay states.

The central caster boundary is now mapped in
`SHADOW_CASTER_ADMISSION.md`. It establishes these additional limits:

- flat `BSShaderAccumulator::RegisterObject_ShadowMapOrMask` is
  `0x14282D800`; the equivalent VR collector is `0x14281C730`;
- both collectors reject `kDecal` before pass generation;
- both have a dedicated `BSInstanceGroup` path;
- ordinary lighting geometry, landscape variants, and LOD variants can still
  generate shadow passes;
- the final collector has no upper/lower-ground semantic and no recovered
  light-space depth-winner test.

Thus a decal-only burrow layer is not the duplicate caster. Two overlapping
ordinary lighting geometries remain a valid mechanism. The presence and cost
of such a pair in a real cell still require runtime identity and depth capture.

## Exterior overdraw hypothesis

The reported behavior that large open areas submit objects behind several
opaque objects can have three separate causes:

1. valid shadow casters hidden from the eye but visible to the sun;
2. conservative precomputed visibility that keeps too many candidates;
3. missing light-space occlusion, causing draws whose depth always loses.

Only category 3 is pure redundant shadow work. Instrumentation must distinguish
the categories rather than count every camera-hidden caster as waste.

## Draw-call reduction after culling

Occlusion reduces object count. Remaining CPU submission can be reduced through:

- static per-cell shadow batches grouped by geometry/material/shader state;
- instancing repeated meshes with compatible alpha/material state;
- reuse of unchanged static depth with dynamic casters rendered on top;
- state sorting that preserves required depth and alpha semantics;
- fused cascade/stereo list construction that avoids duplicate pass objects.

D3D11 has `DrawIndexedInstancedIndirect`, but it does not provide a general
heterogeneous multi-draw command stream. GPU-driven culling is most useful when
objects can first be grouped into a small number of instanced/batched draws.

## Profiling counters

For every shadow output, record:

- scene blocks considered and block-rejected;
- objects visited;
- objects rejected by stock flags/previs;
- objects rejected by receiver-volume bounds;
- objects rejected by cascade light-space bounds;
- objects rejected by light-space Hi-Z;
- accepted jobs, generated passes, and submitted draws;
- triangles before and after tessellation;
- GPU depth samples that pass/fail where available through pipeline statistics;
- separate opaque, alpha-tested, terrain, actor, and static/precombined counts.

## Recommended order

1. Capture caster identities and bounds without changing output.
2. Instrument `VisibilityShadowQuery` output and prove how its five result
   slices feed the later shadow containers.
3. Replace the result bitset spinlock with atomic fetch-or as the minimum-risk
   step. Move to private bitsets plus per-job/per-cascade result shards before
   widening the pool substantially; otherwise `0x1427E0760` becomes the next
   lock bottleneck.
4. Preserve the stock object-to-cascade AABB mask, remove its per-cascade
   materialization locks, and add conservative block bounds.
5. Validate the two-ground-layer hypothesis from captured identities and depth.
6. Add conservative static occluder/Hi-Z rejection.
7. Batch or instance the surviving compatible draws.
8. Combine with wider CPU accumulation and exact shadow-map reuse.

This order first removes work with mathematical bounds, then uses depth
occlusion, and only then changes draw representation.

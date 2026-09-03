# Fallout 4 VR Local and Focus Shadow Performance

**Status:** static CPU topology and per-frame local-map scheduling recovered;
runtime prevalence and timing pending

## Shadow families

FO4VR uses separate local/focus shadow-light classes:

- `BSShadowFrustumLight` constructor `0x1429120E0` creates one `0x110` entry,
  one camera, one culling process, and one accumulator;
- focus producer `0x1429126C0` configures that entry and creates its accumulator
  on demand;
- `BSShadowParabolicLight` constructor `0x142915210` creates one entry or two
  entries according to its constructor flag;
- parabolic vfunction 11 at `0x142916260` submits every selected entry through
  `0x142931940`.

This means a point-style local shadow can require two parabolic maps. It does
not use six conventional cubemap faces in this recovered path.

## Exact per-frame local-light sequence

The local-light loop in frame coordinator `0x142846D60` calls three derived
virtuals in order for accepted work:

| Vtable offset | VR virtual | Frustum | Parabolic | Role |
|---:|---:|---:|---:|---|
| `+0x78` | 16 | `0x142912D00` | `0x1429158A0` | update camera, resolution, culling volume, and eligibility |
| `+0x48` | 10 | `0x142912400` | `0x142915FA0` | collect candidates into accumulators |
| `+0x58` | 12 | `0x142912500` | `0x142916330` | queue selected map entries through `0x142931C50` |

The update call is made for every candidate in the active local-light array.
Portal, multibound, and visibility tests then reject some lights. Every
survivor enters caster collection and queued map preparation. There is no
complete stationary-light or unchanged-caster early-out.

Both update methods recompute distance-adaptive shadow resolution each time,
with a lower clamp of `128`. Persistent cameras and accumulators are reused as
objects, but the completed depth is not validated or reused. A two-entry
parabolic light queues the same path once for each selected entry.

All recovered local entries receive renderer target ID `7` from constant
helper `0x141DB9CF0`. The per-entry slice/viewport state distinguishes their
regions. Target ID equality across frames or lights therefore cannot validate
a cached map.

Flat Fallout 4 preserves the architecture. Its frustum update is
`vfunction15` at `0x1428D9E40`; its parabolic update is `vfunction15` at
`0x1428DADD0`. The class layouts and offsets differ, so a shared conceptual
design still needs separate verified hooks and structures.

## Shared frustum/focus collection

Function `0x142931660` owns the common frustum/focus scene collection path.
For entry `param_2`, it sets accumulator camera `+0x10` from entry camera
`+0x40`, prepares entry culling state `+0xF8`, and then selects one of two
collection sources.

### Normal scene traversal

When owner count `+0x1C8` is zero, the function configures the supplied culling
process and calls:

```text
0x142931660 -> 0x141D4CF30 -> accumulator callback +0x160
```

This is the same synchronous outer traversal used by directional collection.
Accepted-object work can enter the fixed four-participant accumulation mode,
but scene traversal and job capture remain on the caller.

### Portal/cell list traversal

When owner count `+0x1C8` is nonzero, the owner pointer array begins at
`+0x1B8`. For each pointer at index `i`, `0x142931660` scans every previous
pointer from `0` through `i-1`. It submits the pointer to `0x141D4FAB0` only if
no earlier equal pointer exists.

The duplicate removal is stable, but it is quadratic:

```text
comparisons = n * (n - 1) / 2  in the all-unique case
```

After the list is constructed, the function calls `0x141D4CF30` once. Runtime
measurement must establish typical and worst `n`; the static structure is
nevertheless a valid CPU cleanup target.

## Direct cached-candidate path

`BSShadowFrustumLight::vfunction10` at `0x142912400` has a second path when its
cached source pointer is non-null. It walks records of `0x20` bytes from source
`+0x1A8` through count `+0x1B8`, tests record flag bit zero, and directly calls
the accumulator callback at virtual offset `+0x160` for each accepted record.

This loop is serial job capture. With multithreaded accumulation active, the
callback can capture each record for later worker processing, but the record
walk itself is not distributed.

## Parabolic-light serialization

`BSShadowParabolicLight::vfunction10` at `0x142915FA0` configures caster
culling. It uses one process object at global `0x14689B6A0`:

1. construct it once as `BSParabolicCullingProcess`;
2. attach the current light camera, accumulator, and optional second camera;
3. write current-light state into globals beside the process;
4. traverse either the main scene through `0x1427FF370` or a portal subset
   through `0x1427FF5D0`;
5. clear the attached state and release retained references.

The object and its adjacent globals are mutated for each light without a
per-light owner or worker index. Parallel calls into this stock function would
race. This is a direct architectural reason local parabolic-light culling is
serialized even though accepted-object accumulation has workers.

The global process also makes a simple `parallel_for_each(light)` patch unsafe.

### Flat Fallout 4 comparison

Flat `BSShadowParabolicLight::vfunction10` at `0x1428DB460` independently
shows the same owner pattern. It constructs and reuses one global
`BSParabolicCullingProcess` at `0x1467334B0`, writes adjacent current-light
state, traverses the scene or portal subset, and then clears the state. Flat
vfunction 11 at `0x1428DB720` also loops one or two entries serially.

The global parabolic-culling bottleneck is therefore inherited architecture,
not a VR-only regression. FO4VR changes object sizes, offsets, and downstream
task submission, but the safe private-context redesign can be planned for
both binaries with separate verified layouts.

## No-fidelity-loss optimization designs

### 1. Stable linear portal deduplication

Replace the nested previous-item scan with a frame-local stable membership
table:

- reserve for the known input count;
- test and insert the pointer in expected constant time;
- append only first occurrences to the original-order output list;
- pass the same ordered unique list to the stock culling call.

For small lists, a stack-backed flat set can avoid heap allocation. Select the
representation from measured counts. Equivalence is exact when the output
pointer sequence matches stock.

### 2. Per-worker parabolic culling contexts

Recover the complete `BSParabolicCullingProcess` initialization contract and
create one context plus adjacent state per shadow worker. Each job owns:

- one local light;
- its one or two cameras and accumulators;
- its portal/main-scene source;
- a private culling process;
- private accepted-object shards.

Workers perform read-only scene classification. The coordinator merges results
in the stock light order and passes them to existing accumulator/render tasks.
No worker may mutate the single stock global process or D3D11 state.

### 3. Shared immutable scene snapshot

When many local lights query the same attached cells, snapshot the scene-block
and portal-node inputs once. Workers then test blocks against each light's
influence volume before visiting individual objects. This can reduce repeated
pointer chasing and virtual traversal without changing any light radius,
caster, or map resolution.

### 4. Exact local-map reuse

Reuse remains safe only when the light, all accepted casters, portal topology,
map allocation, and relevant material/animation state are unchanged. A
light-only dirty test is insufficient. Static/dynamic depth composition is a
stronger later design after invalidation owners are recovered.

The recovered coordinator makes the opportunity concrete: stock rebuilds the
active entry even when the light is stationary. The safest order is:

1. generation-keyed static caster and draw-packet cache;
2. profiler proof of consecutive-frame projection/allocation equality;
3. persistent static-depth layer;
4. current dynamic-caster layer composed with exact nearest-depth semantics;
5. full rebuild on removal, movement, cell/portal change, material change,
   resolution change, atlas relocation, world-origin shift, or device reset.

Do not bypass only `vfunction12`. The collection step owns current candidate
and transient state, while `0x142931C50` owns queue and transform work. Reuse
must replace the whole map-generation contract at a verified coordinator
boundary or explicitly reproduce every downstream state update.

## Focus pool, cap, and selection

Focus pool initialization `0x142840C40` reads the two focus maximums at
`0x14391FE20` and `0x14391FE38`, corresponding to the adjacent
`iMaxFocusShadows:Display` and `iMaxFocusShadowsDialogue:Display` settings.
Each is clamped to four. The engine allocates one pointer array sized to the
larger clamped value and constructs that many persistent `0x200`-byte
`BSShadowFrustumLight` wrappers.

Values above four therefore cannot create more focus maps through the stock
pool. FO4VR also does not allocate a new frustum-light wrapper for every
selected focus caster every frame.

Selection helper `0x14284F130`:

1. selects the normal or dialogue cap;
2. rejects a candidate whose source pointer is already present in a used
   wrapper at `wrapper +0x1F8`;
3. takes the next unused wrapper while the cap permits;
4. clears selection bit `0x10000000000` on a displaced source;
5. stores the new source at wrapper `+0x1F8` and sets that bit on the source;
6. increments selected count `0x146885D60`.

Reset `0x14284F210` clears the wrapper source pointers, clears the same source
bit, and resets the selected count.

Caller `0x140D89740` owns candidate order. It attempts the player/primary
target first, includes dialogue-related actor targets when applicable, then
walks nearby actor candidates under distance and state checks until the helper
reports that the active cap is full. The helper itself does no rank sort;
preserving caller order is part of focus-shadow behavior.

Frame coordinator `0x142846D60` iterates all selected wrappers. For each it:

- runs focus producer `0x1429126C0`;
- invokes collection virtual slot `+0x48`;
- checks accumulator/pass state;
- prepares focus render descriptors;
- invokes map-preparation virtual slot `+0x58` with mask `0xFF`.

Selected focus shadows therefore multiply complete collection and map work.
Keeping four shadows for quality does not require four independent outer scene
walks.

### Multi-focus fused collection

For the at-most-four selected focus lights:

1. snapshot persistent wrapper/source order;
2. construct a union of relevant scene and portal roots;
3. visit each block/object once;
4. evaluate the unchanged stock predicate for all four focus frusta;
5. emit a four-bit focus-output mask into private ordered shards;
6. expand passes into each focus accumulator in original wrapper order.

Objects near the player commonly share cells and scene roots. A portal or cell
that belongs to only one focus light retains only that light's bit. Unknown
root ownership falls back to the original per-light collector.

This preserves selected actors, four-map quality, per-light camera,
resolution, atlas rectangle, and filter. It changes only shared-candidate
enumeration.

## Required measurements

- eligible frustum, focus, one-sided parabolic, and two-sided parabolic lights
  per frame;
- candidates entering the `+0x78` update, update accepts, collection calls,
  selected entry masks, and queued map preparations;
- consecutive frames with equal light transforms, projections, requested
  resolution, atlas allocations, static generations, and dynamic generations;
- main-scene versus portal-list collection counts;
- portal-list input count, unique count, duplicate count, and comparisons;
- cached-candidate record counts;
- scene blocks and objects visited per light;
- accepted casters and generated passes per map;
- CPU time in `0x142915FA0`, `0x142931660`, `0x141D4CF30`, and accumulator
  dispatch/wait/merge;
- overlap among cell/block inputs queried by multiple local lights;
- render-submission time and GPU time for one-map and two-map lights.

## Boston multiplier interpretation

Static recovery supports a plausible local-light multiplier, but does not yet
prove it dominates downtown Boston. Every accepted frustum light performs one
complete collection and map path. Every accepted two-sided parabolic light
can perform two map entries, and parabolic scene classification is serialized
through one global mutable culling process. Selected focus lights add up to
four more complete frustum collections. These costs multiply the same object
population admitted by the dense scene.

The runtime profiler must therefore report directional, focus, frustum,
one-sided parabolic, and two-sided parabolic work independently. A total
shadow time alone cannot distinguish a distance-driven directional problem
from many repeated local-light maps. The safe first production optimization
depends on that distinction:

- directional dominance favors fused cascade/temporal traversal and wider
  lane accumulation;
- local-light dominance favors private parabolic culling contexts, shared
  immutable scene enumeration, and exact static-depth reuse;
- submission dominance favors pass/draw batching and prepared-packet reuse;
- GPU dominance favors tiled deferred lighting, clear/copy reduction, and
  filter-path work without changing caster coverage.

## Verdicts

| Claim | Verdict |
|---|---|
| Frustum/focus light uses one shadow entry | `CONFIRMED` |
| Parabolic local light uses one or two entries | `CONFIRMED` |
| Portal-pointer deduplication is quadratic | `CONFIRMED` |
| Cached frustum candidates are captured serially | `CONFIRMED` |
| Stock parabolic culling uses one shared mutable process | `CONFIRMED` |
| Flat Fallout 4 uses the same global-process owner pattern | `CONFIRMED` |
| Active local maps have a complete stock unchanged-map early-out | `DISPUTE` |
| Persistent local accumulator means completed depth is reused | `DISPUTE` |
| Local-light culling can be parallelized by calling stock vfunction 10 concurrently | `DISPUTE`, unsafe |
| Private per-worker culling contexts can preserve quality | `DESIGN`, layout and equivalence proof required |
| Normal/dialogue focus maximums are hard-clamped to four | `CONFIRMED` |
| Selected focus wrappers are persistent and source-de-duplicated | `CONFIRMED` |
| Four selected focus maps require four independent scene walks | `DISPUTE`; fused multi-output traversal is a valid design |

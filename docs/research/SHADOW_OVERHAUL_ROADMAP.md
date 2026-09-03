# Fallout 4 VR Shadow Performance Overhaul Roadmap

**Status:** research recommendation; no performance implementation is approved
or complete

## Corrected diagnosis

“Fallout 4 renders every shadow on one CPU core” is too broad.

FO4VR has real parallel stages:

- four accepted-object accumulation participants;
- five-worker precomputed shadow visibility pools;
- PPL preparation across maps;
- a separate render-submission thread.

The performance problem is narrow and fragmented parallelism around large
serial stages:

- fixed worker counts designed for old CPUs;
- two separate hard-coded three-worker shadow pools with one-item atomic
  claims;
- repeated scene-container traversal per cascade and temporal partition;
- serial local-light culling around one global process;
- a per-result reentrant spinlock in visibility processing;
- one-job shared atomic claims;
- serial merge barriers after each output;
- one-unit generic task granularity per map;
- one ordered D3D11 submission consumer;
- many object-level draws and pointer-heavy memory access.

The engine uses several cores, but it cannot expose one coherent shadow frame
graph to a 16-core/32-thread CPU.

## Ranked implementation program

### Phase 0 — measurement contract

Implement bounded in-memory profiling at the recovered boundaries before
changing output:

- stage wall time and thread ID;
- scene blocks and objects visited;
- update mask, cascade, partition, and light family;
- accepted job/pass/draw counts;
- worker utilization, wait, and merge time;
- submission queue depth and callable duration;
- asynchronous GPU timings;
- DSV clear and copy counts, selected target IDs/slices, and fast-clear cost;
- exact shadow-filter value, feature bit, DXBC identity, and comparison-sample
  kernel;
- hull/domain shader binding during every shadow-map draw;
- stable caster identity/order hashes;
- caster geometry/group/property RTTI and complete property flags;
- `BSInstanceGroup` logical instances versus final draw calls;
- landscape, LOD, precombined, alpha-tested, actor, and ordinary static caster
  counts;
- candidate-to-pass expansion at VR collector `0x14281C730`;
- suspected duplicate ground pairs with bounds, cascade mask, light-space
  rectangle, and conservative depth interval.

This phase establishes which work dominates downtown, interiors, open world,
and combat. It also supplies the equivalence oracle for later phases.
`SHADOW_CASTER_ADMISSION.md` defines the exact identity contract and the limits
of what static analysis can prove about overlapping ground representations.

### Phase 1 — low-risk serial-overhead removal

1. Replace the visibility-result reentrant lock in `0x14277EFD0` with aligned
   atomic fetch-or. Preserve one-winner append behavior.
2. Replace the per-object-per-cascade materialization locks in `0x1427E0760`
   with private query-worker lightweight result shards and one stable packed
   materialization pass. Preserve the mask already produced by `0x1428E9C30`.
   Do not treat `0x1428E4450` as a context merge; it owns a different
   visibility structure. Move to independently consumed packed worker
   contexts only after group-boundary equivalence is proved.
3. Replace quadratic stable portal-pointer deduplication in `0x142931660` with
   a stable linear membership structure selected from measured list sizes.
4. Use chunk claims in the existing four-participant accumulation worker to
   reduce shared atomic cache-line traffic.
5. Replace the second pool's per-object dynamic-registry claims with stable
   coarse handle ranges. Preserve its overlap with coordinator packed-list
   materialization and its existing join boundary. The accumulator reserves
   69 output columns per category, but shadow finalization consumes only lanes
   `0..3`; widen `0x14281E400`, `0x14281ED80`, and `0x14281ECB0` together with
   the pool/context/event arrays. Never increase the producer count alone.
6. Snapshot the three-byte traversal mode once at `0x141D4CF30` entry and pass
   it to all packed lane walks instead of calling `0x1427E0D50` per record.
   Writer recovery proves stock changes occur outside the collector region;
   apply hot changes only at a clean generation boundary.
7. Add a worker-to-accumulator first-stream path that retains stock
   `0x142813740`; its deeper refresh helper locks shared pass state. Replay the
   special second stream on the coordinator in original job order. Record all
   path counts and require equivalence before enabling by default. Assign stable contiguous
   job chunks to disjoint reserved accumulator lanes and extend the finalizer
   to the active lane count; do not replay all worker results through lane `0`.
8. Pool recurring `0x4C0` shadow tasks and renderer callable storage only if
   allocation profiling shows material cost.

These changes do not alter caster coverage, map count, resolution, or filter.

The first persistent cache, if Phase 0 shows descriptor construction is
material, stores only attached-caster membership and immutable
geometry/material descriptor identity. It reads live transform, bound,
visibility, fade, and stock cascade/light predicates every frame. Do not make
completed-depth reuse depend on this reduced generation contract.

### Phase 2 — directional traversal fusion

Build one immutable scene snapshot and traverse it once per frame. For every
object:

- apply stock flags once;
- evaluate every selected cascade's light-space predicate;
- on update frames, apply the exact mode-2 temporal routing predicate;
- load each accepted geometry's linked pass list once and append to
  thread-private per-cascade primary-deferred or secondary-normal shards;
- merge in stock block/object order;
- feed the existing map/task/render path.

The upstream Umbra query already receives the complete selected cascade mask
in one call. Extend that shared result into an object-to-cascade mask; do not
repeat the baked visibility query per cascade.

With four cascades forced every frame, this can remove three of four outer
container walks while retaining four cascade tests. With the stock rotating
mask, it can remove one of two average cascade walks. Update-frame temporal
fusion removes one additional partition walk.

Do not alias accumulator pointers. Do not mutate shared shader-property bit 53
from parallel workers.

### Phase 3 — scalable CPU preparation graph

Replace fixed worker arrays with a bounded frame-local scheduler:

- worker target derived from physical cores and measured job count;
- reserve cores for the game, VR runtime, driver, streaming, and submission;
- block/chunk jobs, not one atomic claim per object;
- private contiguous shards per worker and output;
- deterministic ordered merge;
- retained object lifetimes owned by the frame generation;
- one ordered submission owner.

The target is low frame latency, not 100% utilization of all 32 hardware
threads.

Do not activate the dormant deferred-context constructor during this phase.
First prove that parallel packet construction keeps the submission owner fed
and identify its remaining driver cost.

### Phase 4 — local/focus light parallelism

Create one `BSParabolicCullingProcess`-compatible context per worker. Schedule
eligible frustum and parabolic lights across workers using one immutable scene
snapshot. Preserve stock light order at merge/submission.

Add conservative block-versus-light influence rejection before object visits.
One-sided/two-sided parabolic entry behavior and portal-source semantics remain
unchanged.

Fuse the at-most-four selected focus wrappers into one union scene/portal
traversal with a four-bit output mask. Preserve `0x140D89740` selection order,
wrapper/source identity, and all four maps.

### Phase 5 — draw and GPU cost reduction

1. Re-enable and benchmark the verified 8x8 tiled deferred-lighting path as a
   separate many-light sampling optimization.
2. Add per-cascade light-space block and object AABB rejection.
3. Verify the alleged duplicate ground layers through caster/draw capture.
4. Build conservative directional light-space occlusion from guaranteed
   static proxies. Use it to reject depth-redundant lower terrain naturally,
   without a hard-coded ground-layer exclusion.
5. Batch or instance compatible static opaque and repeated-mesh casters.
6. Benchmark the confirmed complete-slice operations. Queued frustum/parabolic
   maps clear their selected slice; directional maps clear the in-progress
   primary slice at interval start and copy the completed primary slice into
   the composite for every queued directional entry. Use regional work only if
   runtime coverage proves a strict sub-rectangle; otherwise test exact
   generation-aware reuse before changing the depth contract.
7. Add static classification/draw-packet caching first. Add stationary local
   static-depth composition only after complete invalidation ownership and the
   atlas copy/merge contract are recovered. Do not begin with arbitrary
   directional depth reuse; its cascade matrices are camera-relative.
8. If final D3D11 submission remains CPU-limited after draw reduction,
   benchmark one deferred recording context per worker. Execute completed
   command lists on the existing owner in stock map order. The engine's active
   renderer-state pointers are global, so the recorder must use explicit
   private state rather than concurrent calls to `0x141D993D0`.

### Phase 6 — spend measured headroom on quality

Only after stock-equivalent performance gains are measured:

- four cascades with fused preparation;
- longer distance;
- higher PCF/filter quality;
- more focus/local shadow lights;
- displacement-correct caster depth if desired;
- adaptive main-view tessellation based on projected error.

Adaptive tessellation is not currently a leading CPU-shadow optimization
because it cannot remove draw submission. All 69 extracted BSLighting hull
shaders require technique bit `0x200` clear, but the verified shadow generator
sets that bit only on some returned pass subfamilies. Runtime HS/DS binding and
primitive capture must determine whether tessellation is a material shadow GPU
cost before any factor replacement is ranked.

## Options rejected by current evidence

| Shortcut | Reason rejected |
|---|---|
| Set `bMultiThreadedAccumulation=1` | rejected at runtime: global activation launches and waits four participants for every tiny traversal, freezes VR startup, and flickers the menu |
| Increase a worker-count immediate | arrays, events, loops, TLS, waits, and merge ownership are fixed together |
| Patch `+0x58` accumulator accesses to `+0x50` | paths implement different temporal routing modes and both traversals remain |
| Run D3D11 immediate-context calls from many threads | violates the recovered single-owner ordered submission contract |
| Enable `0x141D99200` and share stock renderer globals | deferred contexts exist, but global active-state pointers race and no stock command-list lifecycle is present |
| Cull every camera-hidden caster | hidden casters can shadow visible receivers |
| Hard-code removal of a “second ground layer” | gameplay relevance and depth contribution are unverified |
| Lower distance/resolution/filter/cascade count | visible quality tradeoff outside the goal |
| Force four cascades and call it a performance fix | full mask doubles updates versus dormant two-map rotation |
| Add adaptive tessellation to shadow casters immediately | stock shadow technique likely does not bind HS/DS |

## Expected bottleneck movement

The overhaul must anticipate the next limit:

1. Fused traversal reduces main/coordinator memory stalls.
2. Wider preparation moves pressure to serial merge.
3. Ordered shards reduce merge pressure.
4. More prepared draws move pressure to submission.
5. Culling/batching reduce submission and move pressure to GPU raster.
6. Tiled lighting and validated clear/copy fixes reduce GPU work.

No phase is accepted if it only moves a stall while complete frame time does
not improve.

## User-visible invariants

- identical or improved shadow distance and resolution;
- identical caster and receiver coverage;
- no new eye mismatch;
- no new temporal lag, flicker, popping, or stale maps;
- alpha-tested foliage, actors, settlements, destructibles, and moving objects
  remain correct;
- all runtime experiments have a clean stock A/B switch;
- unknown state fails closed to stock.

## Current highest-value next action

Add the Phase 0 profiler and equivalence capture to GPFIX. Static analysis has
identified several valid targets, but only runtime stage timings and caster
counts can decide whether downtown is dominated by directional traversal,
local-light culling, submission draw volume, GPU raster, or several of them.

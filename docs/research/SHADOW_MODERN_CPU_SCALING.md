# Fallout 4 VR Shadow Scaling on Modern CPUs

**Status:** architecture research; no implementation yet  
**Target:** high-core desktop CPUs, including 16-core/32-thread systems  
**Quality rule:** do not reduce distance, resolution, cascade count, caster
coverage, material behavior, filtering, or stereo correctness

**Flat comparison update:** local flat Fallout 4 uses the same fixed
three-workers-plus-caller capture/dispatch/wait/serial-replay topology at
`0x1428608F0`, `0x142860930`, `0x142860CA0`, and `0x142860DB0`. The modern-CPU
width problem is inherited. VR’s 69-column accumulator provides a different
and more direct output-sharding opportunity; flat’s smaller accumulator needs
a separate adapter.

## Recovered stock utilization ceiling

FO4VR has multithreaded shadow accumulation, but it is a fixed-width design:

1. The coordinator traverses scene blocks and captures accepted-object jobs on
   one thread.
2. The engine schedules exactly three accumulation worker jobs.
3. The calling thread also runs the same worker loop.
4. All four participants atomically claim individual jobs.
5. The calling thread waits for the three worker events.
6. The calling thread merges worker-generated records.
7. The next cascade, stereo accumulator, or light starts only after that
   dispatch/wait/merge boundary completes.
8. Final renderer callables are consumed by one `RenderSubmissionThread`.

The maximum active width of the stock accepted-object accumulation stage is
therefore four threads, not the processor's hardware-thread count. Serial
traversal, capture, merge, and submission use one thread.

FO4VR also owns a separate fixed three-worker dynamic-shadow-object scan. It
starts before the coordinator materializes the packed static/direct-object
stream, so some dynamic work overlaps that serial work. It is not part of the
four-participant accepted-job dispatcher and has its own atomic claim index and
wait boundary.

## Fixed-count evidence

| Evidence | Address | Meaning |
|---|---:|---|
| Accumulation subsystem initializer | `0x1428752D0` | constructs a dedicated pool with hard-coded `3` parameters; reserves 4096 job records and 512 retained-object records |
| Worker context static initializer | `0x142B769B0` | constructs exactly three worker contexts and three events |
| Dispatch loop | `0x142875600` | enqueues exactly three worker calls |
| Calling-thread participation | `0x142875600` -> `0x142875A70` | processes jobs as the fourth participant |
| Wait loop | `0x142875600` | waits for exactly three worker events |
| Worker loop | `0x142875A70` | claims one accepted-object job at a time through a shared atomic index |
| Serial merge | `0x142875BA0` | merges all generated records after the barrier |
| State reset | `0x142875CB0` | clears exactly three worker contexts plus coordinator contexts |
| Dynamic scan kickoff | `0x142875720` | enqueues exactly three calls on the second dedicated pool |
| Dynamic scan worker | `0x1428757B0` | claims one registered dynamic object at a time through shared atomic `0x146886C8C` |
| Dynamic scan wait | `0x142875790` | waits for the separate three-worker pool |
| Dynamic pipeline integration | `0x1427E0E10`, `0x1427E0F40` | overlaps the scan with packed-list materialization, then joins it |

The active MO2 `Test` profile sets `bMultiThreadedAccumulation=1`, but the
2026-08-25 runtime stage capture recorded zero accepted-job dispatches,
workers, and merges. The private engine gate at `0x146886C58` was false.
Enabling that verified runtime byte activates the existing four-participant
path; it still cannot use the remaining CPU threads because the pool and
barriers are compiled for three workers plus the caller.

The 2026-08-25 hot A/B rejected global activation. The gate affects shared
scene accumulation, not only shadows. In the menu, the engine
dispatched four participants about 269 times per second while worker CPU was a
small fraction of dispatch wall time. The game froze before world load and the
menu flickered. A production scheduler must aggregate coarse work across
traversals and keep tiny workloads inline; widening or globally enabling the
stock per-traversal barrier is not acceptable. Selective shadow-only use
remains gated by the corrected workload histogram.

## Why 32 hardware threads remain underused

### Width limit

Only three dedicated workers and the calling thread perform accepted-object
accumulation. A 32-thread CPU can therefore leave 28 hardware threads outside
this stage even when the shadow job array is large.

### Per-output barriers

`0x141D4CF30` completes dispatch, wait, and merge before returning. The
directional loop calls it separately for each cascade and, in one VR mode, for
both accumulator `+0x50` and `+0x58`. Work from those outputs is not presented
to one wide scheduler together.

### Repeated serial traversal

The same scene containers can be walked once per cascade for the primary
mode-2 classifier and again for the secondary mode-1 pass builder. Increasing
worker count alone does not accelerate this repeated outer loop.

Collector `0x141D4CF30` also walks three packed lanes sequentially. The lanes
are natural coarse jobs, but grouped-object state in `0x141D4F0E0` and
`0x141D4F490` can cross `0x3A70` page boundaries. A wider scheduler must split
at lane or decoded-group boundaries, not arbitrary record indices.

### Fine-grained atomic contention

Each worker claims one job through the same atomic index. This is reasonable
for four participants but can become cache-line contention with 16 or 32
participants. A scalable design needs chunk claims or prepartitioned ranges.

The dynamic scan independently repeats this pattern at `0x1428757B0`. Three
workers walk the registered-object handle set through atomic index
`0x146886C8C`, one object per claim. Widening both stock pools without changing
claim granularity creates two hot atomic cache lines rather than one scalable
graph.

### Two dedicated three-thread pools

Initializer `0x1428752D0` creates two distinct engine worker pools with the
same hard-coded three-thread constructor parameters:

- `0x146886C60`: accepted-object accumulation workers;
- `0x146886C68`: registered dynamic-shadow-object workers.

The dynamic kickoff schedules worker ordinals `1`, `2`, and `3`. Its worker
resolves registered handles, retains each object during processing, applies
dynamic/shadow state checks, and sends accepted geometry through
`0x14281BBC0`. The coordinator simultaneously walks the packed list in
`0x1427E0E10`, then joins the workers through `0x1427E0F40`.

This overlap is useful and must be preserved. A replacement scheduler should
not serialize the dynamic scan behind static traversal. It should submit both
as graph branches and join only before their shared output is consumed.

### Existing accumulator has 69 columns but consumes four

`BSShaderAccumulator::vfunction45` at `0x14281BD40` forwards ordinary shadow
geometry through mode table slots `15`, `16`, or `17`, all of which resolve to shadow
collector `0x14281C730`. The collector appends each generated pass into:

```text
accumulator + 0x620
+ ((passCategory * 0x45 + outputLane) * 0x18)
```

The `0x45` stride reserves 69 `0x18`-byte output columns for every pass
category. In the recovered shadow paths:

- coordinator/direct work uses lane `0`;
- the three dynamic-registry workers use lanes `1`, `2`, and `3`.

Shadow finalizer entry `0x14281D560` selects pass category `0x1E` and calls
`0x14281E400`. That function checks only the four lane records from category
base `+0x620` through exclusive end `+0x680`.

Merge helper `0x14281ED80` repeats the same four-lane boundary. It:

1. sums the four produced counts;
2. allocates one pointer array;
3. copies lane entries into that array in reverse fill order;
4. sorts the complete array through `0x142823C70`.

Cleanup `0x14281ECB0` again clears only the same four lanes and releases the
temporary pointer array.

Therefore the stock three-worker count is not imposed by accumulator storage:
69 columns already exist. It is imposed by the pool, worker contexts/events,
and three separate four-lane finalizer boundaries. Widening only
`0x142875720` would lose every pass written to lanes above `3`.

A complete incremental widening can use lanes `0..N`, with `N < 69`, after it
replaces all three boundaries and the worker/event arrays together. It must
also preserve the stock comparison order described below.

### Recovered dynamic-lane comparison order

Small arrays use insertion sort `0x142822530`; larger arrays use merge-sort
family `0x142823C70`. The comparator orders pass pointers by:

1. unsigned value at pass `+0x08`, ascending;
2. when equal, unsigned value at pass `+0x48`, descending.

Equal primary and secondary keys retain the order presented to the stable
sort. Because `0x14281ED80` reverse-fills the temporary array, lane assignment
and within-lane append order still determine exact order for fully equal keys.
A wider scheduler must give every input a stable stock-equivalent ordering key
or prove that equal-key order cannot change output. It must not depend on
worker completion order.

### Lane-aware accepted-job merge design

The four-participant accepted-job worker does not write the final accumulator
bucket directly. `0x142875A70` records produced ranges in private worker
contexts, and serial merge `0x142875BA0` replays every first-stream record
through `0x14281E760` into shadow lane `0`. That replay calls pass-update
helper `0x142813740` again before appending.

The reserved accumulator columns permit a lower-serial design:

1. partition captured jobs into stable contiguous job-index chunks;
2. assign every chunk one exclusive accumulator output lane;
3. keep dynamic-registry lanes and accepted-job lanes disjoint;
4. after worker generation, append each chunk's produced ranges to its lane,
   with no shared bucket mutation;
5. extend the final four-lane merge to the exact active lane count;
6. present lanes in ascending original chunk order.

The stock merge reverse-fills its temporary pointer array. If the encountered
lane sequence is the same as the original complete job sequence, the
pre-sort pointer array is byte-for-byte equivalent to stock. The existing
stable comparator then produces the same result, including fully equal keys.

This design removes the shared atomic work index, distributes the replay, and
reduces the serial merge to count/prefix/copy work. It is accepted only after:

- the second output stream is replayed by the coordinator through its stock
  ordered aggregation path;
- each generated pass already owns a current frame stamp or takes the guarded
  stock update path;
- per-lane append ownership is proved private;
- pointer-array identity and sorted order match stock;
- total active lanes remain below the reserved 69-column limit.

Do not assign jobs dynamically to lanes by completion order. Dynamic
work-stealing can still operate inside a chunk only if the chunk emits results
by original job index.

The second worker output stream is replayed by `0x142875BA0` through
`0x14281E7D0`. Outside worker capture, that helper creates a `0x28`-byte
aggregate record from pass-object state and inserts it into the accumulator's
special list at `+0xF5E8` under lock `+0xF600`. During worker capture, it
instead writes raw pass pointers into the worker's second private range.

The first-stream replay's pass-state refresh is not an unprotected mutation.
`0x14281E760` calls `0x142813740`, which reaches `0x141DABC60` when the pass
owns refreshable constant data. That function acquires the pass-state lock at
`+0x58`, checks the frame stamp at `+0xBC`, and performs any buffer resize or
constant-data refresh while holding that lock. Concurrent first-stream replay
can therefore retain the stock refresh call and append only to an exclusive
lane. Bethesda already permits the more complex pass-generation call itself
to execute concurrently under the worker TLS capture context.

The second stream does not require discarding parallel first-stream replay.
Keep second-stream aggregation on the coordinator in original job order while
workers publish their first streams to exclusive lanes. This preserves the
special list's deterministic depth-sort input and removes the dominant lane-0
replay independently of whether a scene produces special aggregate records.

The ordinary shadow collector `0x14281C730` does not directly call this helper,
so the second-stream count is expected to be zero for normal shadow jobs. That
is not accepted from static call shape alone. Phase 0 must count it. Any
nonzero second-stream record takes the stock ordered coordinator replay; it
does not force first-stream records back to lane `0`.

### Serial deterministic merge

All worker records are merged by the calling thread. More workers can increase
merge pressure and memory traffic unless output shards and ordering are
designed for a linear, cache-friendly merge.

The exact merge at `0x142875BA0` is job-ordered, not worker-ordered. Every
captured job is a `0x28` byte record. The worker stores:

- the worker context pointer at job `+0x10`;
- start and produced-count pair for output stream A at `+0x18/+0x1C`;
- start and produced-count pair for output stream B at `+0x20/+0x24`.

The merge walks job indices from zero to count minus one. For each job it
replays stream A through `0x14281E760`, then appends stream B, and clears one
job-state byte. Worker completion order therefore does not control final
record order.

This is useful: a wider pool can preserve existing deterministic merge order
without sorting, provided every job records the same two ranges. Chunk claims
can assign several consecutive job indices to one worker while retaining the
per-job range metadata.

### Single submission consumer

Prepared work ultimately reaches one `RenderSubmissionThread`. CPU scaling
must reduce or batch submission work; it cannot safely make several threads
call the D3D11 immediate context.

### Fixed-width shadow visibility query

Precomputed shadow visibility has a separate high-core limitation:

- `VisibilityShadowQuery` pool: five workers;
- shadow split result pool: five workers;
- exactly five result slices;
- at most five chunks created for each large slice;
- a shared owner-thread/reentrant spinlock is acquired for every result object
  before updating the common visibility bitset.
- `0x1427E0760` then acquires another reentrant spinlock for every relevant
  object-cascade pair while materializing packed split lists.

Addresses are documented in `SHADOW_OCCLUSION_AND_DRAW_REDUCTION.md`. Merely
raising the five-worker pool size can worsen contention. A scalable result
processor should use an atomic bit test-and-set per visibility word, private
per-cascade append shards, and a deterministic merge. Both lock layers must be
removed before the pool is widened substantially.

Flat Fallout 4 requires a separate adapter. Its five visibility workers write
private `0x2008` paged streams in `0x19038` contexts, so the FO4VR
per-cascade packed-context lock patch is not portable by address or layout.
Flat still serializes accepted-object callback lookup and pending-notification
insertion through `0x142809CE0`. A shared high-core algorithm may replace that
hot lookup with immutable callback membership plus private notification sets,
but the surrounding worker/result integration must be implemented
independently for each binary.

Flat also uses a fixed three-way dynamic-object query in
`BSDynamicObjectQueryManager::ExecuteQuery<Umbra::ShadowCullerExt>` at
`0x14286F7B0`. It owns global mutable query state and one wait/merge boundary.
Modernizing only the five-way static Umbra pool would therefore leave dynamic
shadow candidates constrained by a different three-way barrier.

After both flat query domains finish, flat still performs a serial conversion:
`BSPreCulledObjects::AddToShadowCullingGroup` at `0x14280A160` resolves all
pre-culled IDs and direct object records into one group. Directional
`AccumulateFromLists` at `0x1428CA7D0` then repeats clip-plane setup and
`BSCullingGroup::AccumulatePasses` once per cascade. A modern scheduler should
retain the shared object identity set, calculate cascade membership once, and
partition immutable object-plus-cascade work across workers instead of
re-entering the complete group once per cascade.

### Additional three-way render partition

Global `0x14391FE08` is initialized to `3` in the current local executable.
The accumulator partition helper at `0x14281BF40` divides its pending pass
count by this value and advances only one partition per call. The directional
cascade producer also consumes the same value when calculating its partitioned
work interval.

This is a separate fixed three-way render/preparation partition in addition to:

- four-participant accumulation;
- five-worker precomputed shadow visibility;
- one final submission thread.

The stock frame therefore passes through several incompatible narrow pools and
barriers instead of presenting the complete shadow workload to one scheduler.

## No-quality-loss scalable design

### Stage 1: frame-local immutable shadow snapshot

Before worker dispatch, capture only stable inputs needed for the current
shadow build:

- selected lights, cascades, entries, and temporal partitions;
- exact stock camera/frustum and visibility predicates;
- object references with lifetime retained through the build;
- collection, block, and object indices used as deterministic ordering keys;
- material, alpha-test, skinning, transform, and render-pass inputs that the
  stock accumulator reads.

The snapshot ends before any D3D11 call. It must not retain transient engine
pointers beyond the frame/build lifetime.

### Stage 2: fused block traversal

Preserve the object-to-cascade mask already computed by `0x1428E9C30`. Walk
each eligible scene block once. For every object, evaluate the unchanged stock
predicate for every selected temporal partition and local-light output. Store
the mask and original ordering key.

This removes repeated container walks while preserving the exact result of
each original per-output test.

### Stage 3: topology-aware chunk scheduling

Schedule block or object chunks, not individual objects. A suitable initial
policy is:

```text
available = logical processors exposed by the process
reserved  = threads needed by simulation, submission, streaming, and VR
maximum   = available - reserved
workers   = clamp(workItems / minimumChunkWork, 1, maximum)
```

The exact reserve and chunk thresholds must come from profiling. On a
16-core/32-thread processor, using all 32 threads can be slower than using the
physical cores or a subset because shadow preparation competes with the game,
VR compositor, driver, streaming, and submission threads. “Properly use the
CPU” means minimize frame latency, not force every hardware thread to 100%.

Each worker writes to private per-output shards. It does not call the stock
accumulator concurrently unless that accumulator operation has been proved
thread-safe for independent contexts.

Treat the registered dynamic-object scan as a separate producer in the same
frame graph. Partition the stable handle snapshot into coarse ranges rather
than preserving the stock one-object atomic claim. The dynamic and
static/precombined producers can run concurrently and merge by their original
source-order keys.

### Stage 4: deterministic merge

Merge shards by the original stable ordering key. The output for every
cascade, partition, light, and material bucket must match stock identity and
order.
Use precomputed shard ranges so the merge performs sequential reads without a
global comparison sort where possible.

### Stage 5: stock-compatible submission

Feed the merged lists into the existing map/task/submission path. Preserve one
owner for the immediate context. Parallel CPU preparation and single ordered
submission are compatible; concurrent immediate-context mutation is not.

## Implementation strategies

### Strategy A: extend Bethesda's accumulation pool

Replace the fixed three contexts with dynamically allocated contexts and
events, enqueue `N-1` workers, let the calling thread participate, and retain
the stock accumulator's worker behavior.

Advantages:

- smallest behavioral change;
- reuses Bethesda's existing multithread-safe accumulation mode;
- preserves stock pass generation and merge semantics.

Limitations:

- does not remove repeated per-cascade temporal-partition traversal;
- existing one-job atomic claim can limit high-core scaling;
- static global context arrays and fixed cleanup/wait loops require complete
  replacement, not immediate-byte count patches;
- gains are bounded by serial traversal and merge.

The separate dynamic-registry pool has a better incremental seam than first
assumed because the accumulator already reserves 69 output columns. It still
requires replacing the pool/context/event arrays and every four-lane
merge/cleanup bound as one change.

### Strategy B: fused traversal plus extended stock workers

Fuse cascade and temporal-partition classification, then submit accepted
object/output work to an expanded version of Bethesda's worker mode.

Advantages:

- removes the main repeated serial work;
- preserves stock accumulator behavior;
- scales both across objects and across cascade/partition outputs.

This is the strongest incremental architecture if equivalence capture proves
that fused classification can reproduce every output exactly.

Use the lane-aware accepted-job merge rather than sending every worker result
back through serial lane `0`. The existing 69-column accumulator layout can
support a 32-thread target without increasing `BSShaderAccumulator`, but the
active-lane count and all finalizer bounds must be explicit.

### Strategy C: new shadow preparation graph

Build a frame-local graph of block chunks, output masks, and accumulator work
on a modern scheduler, then submit immutable results to the stock renderer.

Advantages:

- best control over load balancing, memory layout, and high-core scaling;
- can combine directional, focus, and local-shadow preparation in one frame
  graph;
- can later support exact map reuse and static/dynamic caching.

Risks:

- largest reverse-engineering and lifetime burden;
- must reproduce grouping, TLS behavior, retained references, and merge order;
- requires strict fail-closed fallback to stock for unsupported cases.

## Expected scaling limits

No speedup estimate is accepted without measurements. Amdahl's law applies:
expanding the four-way accumulator to 16 workers cannot produce a 4x complete
frame improvement if traversal, merge, submission, simulation, or GPU work is
the dominant fraction.

The path to a large FPS increase is therefore combined:

1. remove repeated cascade/temporal-partition traversal;
2. widen accepted-object accumulation beyond four participants;
3. reduce atomic contention with chunk scheduling;
4. widen the separate dynamic-object scan without losing its overlap with
   static materialization;
5. remove the per-object visibility-result spinlock;
6. reduce serial merge cost through ordered shards;
7. remove provably redundant maps/draws through exact reuse;
8. keep submission ordered but reduce its draw/state volume;
9. verify the GPU does not become the new bottleneck.

## Precomputed visibility result deduplication

Shadow visibility result processor `0x14277EFD0` takes a reentrant owner lock
for every returned object to test and set one bit in owner bitset `+0x70`.
That lock is unnecessary for the operation itself. An aligned atomic fetch-or
can return the old bit and elect exactly one append owner. This is an
independent low-risk CPU improvement before a wider scheduler.

At higher worker counts, nearby object indices can still contend on the same
bitset cache line. The scalable design gives every worker a private bitset and
result shard, then performs an ordered union after the query barrier. Do not
widen the current pool while retaining either the reentrant lock or one shared
hot bitset.

The following split materializer must also change. Give every query worker a
private lightweight result shard, retain the stock mask from `0x1428E9C30`,
and materialize in original query/object order. A full private packed context
is safe only if downstream traversal consumes worker segments directly; the
stock `0x180` context has four paged lanes and no recovered merge function.
Replacing only the first bitset lock leaves the per-cascade spinlocks in place.

## Using recovered headroom for higher quality

Quality increases are a later, explicit consumer of measured headroom:

- longer directional shadow distance;
- more cascades with stable coverage;
- higher shadow-map resolution;
- higher-quality PCF or improved filter kernels;
- more focus/local shadow lights;
- more complete alpha-tested caster coverage.

These controls must remain separate from the performance overhaul. The first
acceptance target is identical output at lower CPU frame time. Higher-quality
presets can then spend only the verified surplus without hiding performance
regressions.

## Required proof before implementation

- CPU time split among traversal, capture, worker processing, wait, merge, and
  submission;
- accepted-object counts and job counts per cascade/partition/light;
- worker utilization and imbalance across all four stock participants;
- dynamic-scan worker utilization, registered-handle count, objects accepted,
  overlap with coordinator materialization, and join wait;
- per-lane pass counts, final merged count, comparison keys, and equal-key
  order hash;
- identity and order comparison of the mode-2 deferred and mode-1 normal
  partitions at `+0x50` and `+0x58`;
- equivalence of fused and stock per-output lists;
- lifetime proof for objects processed after snapshot;
- correct behavior during cell changes, animated casters, settlements,
  weather/time changes, world-origin shifts, and device reset.

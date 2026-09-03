# GPFIX Shadow Phase 0 Profiler Design

**Status:** implementation contract; no profiler code is authorized or present  
**Target:** Fallout 4 VR 1.2.72  
**Output invariant:** stock rendering and ordering remain unchanged

## Purpose

The Phase 0 profiler must identify which shadow stages dominate real FO4VR
frames and produce the equivalence evidence required for later culling,
parallelization, caching, and batching.

It must answer these questions without changing a caster, pass, map, draw,
resource, shader, or setting:

1. How much CPU time belongs to query, materialization, traversal, pass
   generation, merge, preparation, and submission?
2. How many objects become cascade records, passes, packets, draw ranges, and
   final D3D11 draw calls?
3. How much existing instancing/precombination is present?
4. Which objects appear to be duplicate ground representations?
5. Which submitted casters never win shadow depth?
6. What is the GPU time for directional, focus, frustum, and parabolic maps?
7. How does every count and stage time change with distance and scene density?

## Non-negotiable behavior

- no rejection, reordering, batching, caching, or replacement;
- no file I/O, formatting, heap allocation, or unbounded work in shadow hot
  paths;
- no immediate-context call from a new thread;
- no current-frame GPU query wait;
- bounded memory and explicit overflow counters;
- disabled mode fails closed and leaves only the unavoidable detour cost;
- unknown identity or ownership records `unknown`; it does not dereference an
  unproved engine pointer;
- runtime-version and exact-site verification precede every native hook;
- every feature has a clean runtime stock/pass-through switch.

## Recovered observation boundaries

### Frame and light ownership

| Boundary | Address | Required context |
|---|---:|---|
| Shadow frame coordinator | `0x142846D60` | frame ID, active light families, selected cascade mask |
| Directional producer | `0x14290DBD0` | cascade count, matrices, split distances |
| Directional collection | `0x14290D640` | cascade, temporal partition, accumulator identity |
| Local/focus collection | `0x142931660` | light identity, map entry, portal/candidate source |
| Local light update/eligibility virtual | coordinator call at `0x142846D60`, slot `+0x78` | family, candidate/accepted result, transform, projection, requested resolution |
| Local candidate collection virtual | coordinator call at `0x142846D60`, slot `+0x48` | family, source path, candidates, accumulator identity |
| Local queued map virtual | coordinator call at `0x142846D60`, slot `+0x58` | selected entry mask, queued entries, reuse opportunity |
| Common map renderer | `0x142931940` | target, slice, viewport, clear scope |
| Local queued preparation | `0x142931C50` | transient-owner reset, target/camera binding, enqueue count, output-transform update |
| Queued shadow task execution | `0x1428CB530` | task/map attribution on submission owner |

### Visibility and caster expansion

| Boundary | Address | Measurements |
|---|---:|---|
| Shared precomputed query | `0x14277D010` | query distance, candidates, results, five-slice balance, time |
| Result processor | `0x14277EFD0` | results, dedup wins, lock/spin/Sleep behavior |
| Object-to-cascade mask | `0x1428E9C30` | selected-bit histogram and time |
| Cascade materializer | `0x1427E0760` | object-cascade pairs and lock behavior |
| Packed writer | `0x141D4F840` | object identity, lane, bounds, classification bytes |
| Packed collector | `0x141D4CF30` | three-lane total, jobs captured, time |
| Inner packed loops | `0x141D4F0E0`, `0x141D4F490` | pages, records, combined runs, callbacks, time |
| Caster/pass collector | `0x14281C730` | candidate identity, passes returned, categories and buckets |

### Parallel accumulation and submission

| Boundary | Address | Measurements |
|---|---:|---|
| Four-participant dispatch | `0x142875600` | job count, coordinator work, wait |
| Accumulation worker | `0x142875A70` | thread, claimed jobs, elapsed time |
| Serial merge | `0x142875BA0` | pass records, fast/no-op update opportunities, time |
| Dynamic scan kickoff | `0x142875720` | registered-object count, three worker tasks, start generation |
| Dynamic scan worker | `0x1428757B0` | thread, atomic claims, resolved/accepted objects, elapsed time |
| Dynamic scan wait | `0x142875790` | join time and overlap with coordinator work |
| Four-lane shadow merge | `0x14281ED80` | counts in lanes 0..3, temporary merged count, sort time, equal-key order hash |
| Accepted-job second-stream replay | `0x14281E7D0` | records by shadow family/mode, special aggregate insertions, lock time |
| Shadow task enqueue | `0x1428BC4B0` | task count, family, queue depth, allocation time |
| Prepared range dispatcher | `0x1428AA8D0` | ordinary and bulk ranges, passes/packets, time |
| Bulk packet consumer | `0x141D97AA0` | packets, state changes, uploads, draw ranges, time |
| Geometry draw dispatcher | `0x1428909C0` | geometry type and ordinary draw expansion |

### Exact D3D11 calls

D3D initialization `0x141D9BC60` stores the immediate
`ID3D11DeviceContext` at `0x146235AB0`.

| Vtable offset | Method |
|---:|---|
| `+0x60` | `DrawIndexed` |
| `+0x68` | `Draw` |
| `+0xA0` | `DrawIndexedInstanced` |
| `+0xA8` | `DrawInstanced` |

For tessellation census, also observe `HSSetShader` at immediate-context vtable
`+0x1E0` and `HSSetConstantBuffers` at `+0x1F0` while the same verified shadow
scope is active. Record shader identity and hull slot-2 buffer identity. Full
constant-buffer content capture is a later diagnostic level because it must
follow the engine's existing update lifetime without adding a synchronous map.

The SDK-verified adjacent methods relevant to shadow profiling are
`ClearDepthStencilView` at `+0x1A8`, `ExecuteCommandList` at `+0x1D0`, and
`FinishCommandList` at `+0x390`. Do not infer these offsets from decompiler
variable names.

These methods are counted only while a verified shadow attribution scope is
active on the calling thread. Calls outside that scope pass through without
profiling work.

## Attribution stack

Use a fixed-depth thread-local stack, not one global current-shadow variable.
Nested renderer helpers and third-party hooks can re-enter lower boundaries.

Each stack entry stores value or stable non-owning IDs only:

```text
frame
shadow family
light identity
entry/map identity
cascade/split
temporal partition
target ID and array slice
viewport
accumulator pointer
task pointer/generation
```

The stack has a small fixed capacity. Overflow increments a counter and
disables attribution for the unmatched nested scope. It never allocates or
overwrites an older entry.

RAII scope objects restore the prior context on every normal exit. Native hook
trampolines must also restore context when the original returns an error.
Exceptions never cross the plugin/runtime boundary.

## Per-thread shards

Do not increment shared counters for every object or draw. Register a bounded
number of thread slots outside hot traversal and write to one cache-line-aligned
shard per thread.

One shard contains:

- stage call counts and timestamp-cycle totals;
- object, cascade-pair, pass, packet, range, draw, triangle, and instance
  counters;
- fixed histograms for cascade-mask population, geometry type, pass category,
  material family, and draw API;
- lock attempts, spins, Sleep fallbacks, and worker claims;
- shadow accumulator lane counts and comparison-key histograms;
- bounded identity records in diagnostic mode;
- overflow counts for every bounded array.

The frame coordinator merges completed shards only after all corresponding
shadow work and submission attribution for that generation have completed.
Do not merge while workers can still write the generation.

## Timing

Use a low-overhead monotonic CPU counter for nested stage scopes. Store raw
ticks and convert outside hot paths.

Measure both inclusive and directly owned time where nesting matters. The
initial report must avoid summing inclusive times as though they were
independent.

Capture thread ID at scope entry only where thread ownership is itself a
measurement. Do not call `GetCurrentThreadId` again for every nested counter
when a registered thread slot already owns a stable ID.

## Object and pass identity

Normal mode stores aggregate hashes. Diagnostic mode stores a bounded ordered
sample.

Required identity fields:

- NiAVObject pointer and full flags, including app-culled bit 0 and inverted
  no-shadow bit 40;
- geometry pointer, RTTI/NiRTTI, and type byte at VR `+0x198`;
- parent/group identity and `BSInstanceGroup` classification;
- shader property pointer, RTTI, full 64-bit flags, and frame stamp;
- material pointer, RTTI, and recovered virtual feature/classification value;
- root/node/mesh identity only when available through a stable owner;
- world sphere/AABB and stock object-to-cascade mask;
- pass pointer, order, category `+0x4C`, metadata, technique, and bucket;
- prepared packet and draw-range count;
- final D3D method and arguments.

Important geometry classes include:

- type `0x0F` `BSCombinedTriShape`;
- type `0x0A` `BSMultiStreamInstanceTriShape`;
- type `0x08` `BSSubIndexTriShape`;
- type `0x07` `BSMultiIndexTriShape`;
- type `0x06` `BSLODMultiIndexTriShape`;
- type `0x05` `BSMeshLODTriShape` family;
- type `0x03` `BSTriShape`;
- dedicated `BSInstanceGroup` collector path.

Never use a raw pointer as the only cross-frame identity. Pair it with frame or
owner generation and class/lifetime evidence.

## Duplicate-ground analysis

The normal profiler does not compare every object pair. That would be
quadratic.

Use a bounded spatial key per shadow output:

```text
cell/precombined owner
quantized world X/Y footprint
geometry/material family
cascade
```

Within each key, retain a small bounded set of candidate layers ordered by
world/light depth. Report pairs only when:

- projected rectangles overlap materially;
- their vertical/light-depth separation is plausible;
- both reach pass or draw generation;
- both are ordinary opaque/landscape/precombined candidates rather than
  decals or water mode `0x0E`.

Diagnostic validation can replay a bounded pair and determine whether the
farther draw wins any shadow depth sample. The ordinary profiler does not read
back a depth map per object.

## Existing grouping reports

Report these levels separately:

1. ordinary candidate object;
2. type-`0x0F` combined traversal group and packed run length;
3. `BSInstanceGroup` and logical instance count at `+0x3A00`;
4. linked pass count;
5. prepared packet count;
6. packet draw-range count;
7. final `Draw*` calls, indices/vertices, and instances.

This prevents pass counts from being presented as draw counts and prevents
already-instanced objects from inflating a theoretical batching estimate.

## GPU timing and statistics

Preallocate D3D11 timestamp, disjoint, and pipeline-statistics query pools.
Associate query pairs with the attribution entry and frame generation.

Rules:

- issue queries on the existing submission owner only;
- read results several frames later;
- if a result is not ready, skip it and try later without a blocking flag;
- abandon stale generations after a fixed bounded delay;
- separate directional primary, directional composite/secondary, focus,
  frustum, parabolic, clear, and copy scopes;
- record disjoint/invalid results explicitly.

GPU statistics are sampled, not necessarily enabled for every map in every
frame. Query overhead must be measured.

## Output and hot reload

The profiler uses three runtime levels:

```text
0 = disabled/pass-through
1 = aggregate CPU and draw counters
2 = bounded identity and duplicate-ground diagnostics
3 = aggregate plus sampled GPU queries
```

Hot changes take effect only at a clean frame-generation boundary. Disabling
waits for in-flight diagnostic generations to retire; it does not destroy a
query or shard that is still owned by submission.

Summaries are formatted and written only from a safe non-render callback or an
explicit user-triggered dump after shard merge. Output frequency and record
count are bounded.

## Overhead calibration

Every scene capture includes:

1. unhooked or fully disabled baseline;
2. hooks installed, profiler level 0;
3. level 1 counters;
4. level 2 identity sampling;
5. level 3 sampled GPU queries.

Report profiler overhead separately. A measured stage cost is invalid when the
profiler changes full-frame CPU time beyond the accepted diagnostic tolerance
or causes queue timing to move materially.

## Controlled test matrix

Minimum scenes:

- dense downtown exterior;
- open long-distance exterior;
- interior with several local shadow lights;
- actor/combat and alpha-tested vegetation;
- settlement edits and moving objects;
- cell attach/detach and world-origin shift.

For the distance sweep, keep resolution, cascade count, filtering, weather,
time, pose, local lights, and focus settings fixed. Capture complete four-frame
directional mask cycles after warm-up.

## First implementation slice

The first approved code slice should include only:

1. verified hook-site installation and pass-through toggles;
2. shadow attribution stack;
3. per-thread aggregate CPU counters;
4. caster/pass counts at `0x14281C730`;
5. exact shadow-scoped `Draw*` counts;
6. bounded end-of-frame merged summary;
7. off/aggregate overhead calibration.

The aggregate summary must also count local-light candidates, update accepts,
collection calls, selected entries, and queued preparations by frustum,
focus, one-sided parabolic, and two-sided parabolic family. These are scalar
counters and do not require persistent caching or identity diagnostics.

Do not include occlusion, rejection, batching, persistent caching, shader
replacement, or GPU query pools in the first slice. Add identity diagnostics
and GPU queries only after the aggregate profiler is stable and measured.

## Acceptance

- byte-verified hooks install only on the supported runtime;
- disabled and enabled modes preserve identical caster/pass/draw sequences;
- no per-object allocations or logging;
- no missing shard generations or writes after retirement;
- overflow is visible and fails open;
- profiler overhead is measured;
- both eyes and all shadow families remain visually unchanged;
- uninstall/shutdown and device reset leave no patched COM vtable or live query
  ownership behind.

## Implementation checkpoint: 2026-08-25

The first aggregate instrument is implemented in GPFIX and auto-deployed for
runtime validation. The implementation is fail-closed and defaults to level
`0`.

Implemented boundaries:

- VR frame coordinator `0x142846D60`;
- caster/pass collector `0x14281C730`;
- pass-record append `0x1428206D0`, counted only inside collector scope;
- existing shadow queue `0x1428BC4B0`;
- existing prepared-task execution `0x1428CB530`;
- existing mode-`0x1E` shadow-map task execution `0x1428CB6C0`;
- all four owned direct D3D11 draw forms, counted only inside a shadow-task
  attribution scope.

The native profiler uses exact entry-byte gates, a fixed eight-entry TLS
attribution stack, 64 fixed per-thread counter shards, and no allocation,
logging, COM calls, or engine-pointer retention in hot paths. The existing
five-second reporter merges cumulative shards and emits bounded deltas.

Runtime control is `[ShadowProfiler] iLevel=0|1`. The generated configuration
template documents this control, but no production INI was modified.

Validation completed:

- capped `custom-fast` Release build passed;
- all existing build-time source contracts passed;
- the build artifact and auto-deployed DLL have identical SHA-256 hashes.

Still required before the profiler is accepted:

- verify all three new native identity gates install at runtime;
- capture level-`0` and level-`1` frame-time overhead;
- confirm task-scoped D3D draw attribution is nonzero and complete;
- add family-specific local, directional, focus, frustum, and parabolic
  counters after the aggregate ownership paths are proven;
- add GPU query sampling only after the CPU profiler is stable;
- compare VR boundaries with their flat equivalents before sharing addresses
  or layouts.

## Verified Phase 0.1 timing decomposition

The broad profiler is sufficient to prove that the hooks and shadow-task
attribution work. It is not sufficient to calculate the serial fraction.
Ghidra verification on 2026-08-25 recovered the next CPU boundaries and their
exact signatures:

| Stage | FO4VR address | Verified signature | Measurement |
|---|---:|---|---|
| Packed scene traversal | `0x141D4CF30` | `void(accumulatorOwner, accumulator*)` | full traversal plus optional accumulation dispatch |
| Begin accepted-job capture | `0x1428755C0` | `void(accumulator*)` | start of serial traversal/capture interval |
| Dispatch, caller work, wait, merge | `0x142875600` | `void()` | fixed four-participant wall time |
| Accepted-job worker | `0x142875A70` | `void(workerContext)` | aggregate worker CPU and per-thread distribution |
| Serial replay/merge | `0x142875BA0` | `void()` | first-stream pass replay plus ordered second-stream aggregation |
| Dynamic scan kickoff | `0x142875720` | `void(accumulator*)` | fixed three-worker launch |
| Dynamic scan worker | `0x1428757B0` | `void(workerOrdinal)` | dynamic-object CPU and per-thread distribution |
| Dynamic scan join | `0x142875790` | `void()` | dynamic branch completion boundary |

The capture interval from the return of `0x1428755C0` to the entry of
`0x142875600` is the serial scene traversal and accepted-job capture cost. The
`0x142875600` total contains scheduling, calling-thread worker execution,
waiting for three worker events, serial replay/merge, and reset. Hooking the
worker and merge children allows those costs to be separated without patching
instructions inside the function.

The dynamic scan is a separate graph branch. Its worker CPU sum and kickoff to
join wall latency must be reported separately because the engine overlaps it
with packed-list materialization. Adding its CPU time directly to the main
wall time would double-count overlap.

These boundaries are candidates for the next profiler revision only after the
current broad counters prove runtime installation and acceptable overhead.

## Queue-family attribution census

The queue helper `0x1428BC4B0` has eleven verified direct code call sites:

- eight inside frame coordinator `0x142846D60` at `0x14284760E`,
  `0x142847DEE`, `0x1428480E4`, `0x142848106`, `0x142848257`,
  `0x142848567`, `0x14284858D`, and `0x1428486E3`;
- three inside secondary coordinator `0x14284BD00` at `0x14284C166`,
  `0x14284C892`, and `0x14284C962`.

The first coordinator contains the verified directional producer at
`0x1428478EB`, focus producer at `0x142847EAC`, focus/local collection virtual
calls, and three map-preparation virtual calls. A raw queue count is therefore
useful but not a family count. Phase 0.1 must classify the exact return address
and producer/task ownership rather than assign every queue call to the closest
source line. Unknown call sites remain `unknown`; they must not be silently
reported as directional or local shadows.

## First valid Boston capture: 2026-08-25

Commit `a71cf03` produced the first valid broad capture. All three core native
hooks installed, the profiler reported no attribution overflows, and no thread
shard was dropped. The three final stable five-second intervals contained 899
coordinator frames in total.

Aggregate stable rates:

| Counter | Total | Per coordinator frame |
|---|---:|---:|
| Caster collector calls | 702,314 | 781.2 |
| Generated pass records | 573,328 | 637.7 |
| Queued map tasks | 5,394 | 6.0 |
| Executed task callables | 9,000 | 10.0 |
| Indexed draws | 435,775 | 484.7 |
| Non-indexed draws | 130,709 | 145.4 |
| Indexed-instanced draws | 4,500 | 5.0 |
| Total direct draws | 570,984 | 635.1 |
| Submitted elements | 1,377,885,774 | 1,532,687 |
| Submitted instances | 575,484 | 640.1 |

Generated pass records and final direct draws differ by less than one percent
in this capture. The result does not prove that every individual pass maps to
one draw, because queue/task scope and collector scope are different
boundaries. It does establish that stock grouping is not materially reducing
the aggregate draw count in this scene. Only about five indexed-instanced
draws occur per frame.

The broad coordinator averaged approximately 1.54 million TSC ticks per frame.
The task execution scopes averaged approximately 1.53 million TSC ticks per
frame, but those values must not be added without overlap and TSC-frequency
calibration. Caster collector time is nested inside coordinator time.

This capture authorizes the next diagnostic refinement, not a production
batching change. The detailed stage profiler now separates traversal, serial
capture, dispatch/wait, worker CPU, serial merge, and the overlapping dynamic
branch.

## First detailed Boston capture: 2026-08-25

**Correction:** this revision counted every caller of shared traversal helper
`0x141D4CF30`, not only shadow callers. The 7.67 calls-per-frame and
approximately 71-percent coordinator comparison must not be presented as
shadow-only cost. Those values are retained below only as historical
broad-helper evidence.

Commit `63a7327` installed all detailed stage identities. Across the final five
stable intervals:

- 1,541 coordinator frames were observed;
- traversal ran 11,813 times, or 7.67 calls per coordinator frame;
- traversal consumed 2,005,542,570 TSC ticks, or 1.30 million per frame;
- the coordinator consumed 2,818,086,132 TSC ticks, or 1.83 million per frame;
- traversal therefore accounted for approximately 71 percent of measured
  coordinator ticks;
- accepted-job capture, dispatch, worker, and merge counters were all zero;
- the dynamic branch launched once per coordinator frame;
- it executed exactly four worker calls per launch;
- aggregate dynamic-worker CPU was 10.39 million TSC ticks per frame;
- kickoff-to-join-completion wall latency was 2.85 million TSC ticks per
  frame;
- actual join waiting was only about 16.9 thousand TSC ticks per frame.

The dynamic aggregate CPU must not be added to coordinator wall time. Four
workers overlap, and the near-zero final join wait shows that the branch
normally completes before its consumer reaches the barrier.

The zero accepted-job counters prove the runtime takes the serial fallback.
Getter `0x1428751D0` reads private byte `0x146886C58`. Setter `0x1428751C0` is
its only direct writer, through console toggle `0x140517FA0`. The active INI
contains `bMultiThreadedAccumulation=1`, but pool initialization does not copy
that setting into the private byte. A hot A/B of this verified stock path is
the next low-risk performance experiment before any replacement scheduler.

## Rejected stock-accumulation experiment: 2026-08-25

The verified private gate was enabled in commit `8cc09df`. Runtime behavior
was unacceptable: the game froze before loading the world and the menu
flickered heavily. The production gate was returned to zero immediately, and
the behavior control was removed from GPFIX rather than shipped disabled.

The failed run explains why the stock path is not a production solution. Once
the pool became available, the menu produced approximately 1,344 to 1,350
traversals every five seconds. The engine performed one full dispatch and
barrier for every traversal and invoked exactly four worker calls each time.
Worker CPU was only about 10 to 15 percent of dispatch wall time; dispatch,
waiting, and synchronization consumed almost the complete traversal interval.
No normal coordinator frames or dynamic-caster frames completed.

This rules out globally enabling Bethesda's dormant path. A replacement must
avoid per-traversal worker launch and barrier overhead. Valid designs batch
many output traversals into one frame graph or retain persistent workers with
coarse stable chunks. Tiny or empty workloads must remain inline.

The global gate affects non-shadow callers of `0x141D4CF30` as well. The menu
freeze rejects global activation; it does not prove that selective,
workload-thresholded use for large shadow traversals is invalid.

## Verified shadow-only traversal census

The corrected profiler classifies `_ReturnAddress()` and counts only these
exact shadow call sites:

- directional returns `0x14290D90D`, `0x14290D9CD`, `0x14290D9E2`, and
  `0x14290DB92`;
- shared frustum/focus returns `0x14293181F` and `0x1429318CA`;
- parabolic main-scene return `0x1427FF56B`.

Other callers are excluded. Each verified traversal records collector calls,
generated pass records, TSC ticks, family, maxima, and one fixed workload bin.
The census determines whether large shadow traversals can amortize a scoped
worker dispatch or whether repeated small traversals must be fused.

## Shadow-only Boston distribution: 2026-08-25

Across four stable intervals, 1,186 coordinator frames produced 5,534 verified
shadow traversals, or 4.67 per frame:

- 3,162 directional calls, or 2.67 per frame;
- 2,372 parabolic calls, or exactly 2.0 per frame;
- no frustum/focus calls in this scene.

Exactly 2,372 traversals occupied the `64-127` collector bin. They contained
180,666 collector calls and 128,258 pass records: approximately 76 collectors
and 54 passes per workful traversal. Every other verified traversal occupied
the zero-collector bin. Maximum observed workload was 86 collectors and 56
passes. No traversal reached `128+` collectors.

Verified shadow traversal consumed about 572 thousand TSC ticks per
coordinator frame, approximately 36 percent of measured coordinator ticks.
Directional calls owned about 94.5 percent of verified shadow-traversal ticks.

This rejects per-traversal worker dispatch for the captured scene. The largest
workload is too small to amortize Bethesda's worker launch and barrier. The
next safe design evidence is an exact bounded identity/order overlap census
between the two workful directional traversals per frame. High overlap selects
one fused traversal with multiple ordered outputs.

## Directional identity overlap: 2026-08-26

Across 2,320 stable coordinator frames, the two workful directional traversals
had 177,399 matched geometry identities out of 177,399 minimum identities.
Every frame was an exact set match and an exact order match. No identity was
dropped, and no frame produced an unexpected third workful traversal.

Call-site ownership is exact:

- return `0x14290D9E2` executes exactly twice per frame and owns all workful
  collector/pass activity;
- return `0x14290D9CD` executes about two-thirds of frames and owns no central
  collector/pass activity in this capture;
- returns `0x14290D90D` and `0x14290DB92` were inactive.

The two `D9E2` calls are secondary-accumulator traversals for two selected
directional cascade entries. This proves that one ordered geometry enumeration
can feed both cascade outputs. Before behavior changes, the profiler must also
compare accumulator preamble `0x14281DA40` and virtual input
`0x14281BD40` event streams; geometry-only replay is insufficient if those
side effects differ.

The first event capture used 256 stored events and was invalidated by runtime
overflow. Each workful traversal receives roughly 1,038 accumulator-virtual
inputs before only about 77 reach the final collector. No accumulator-preamble
event occurred. The truncated exact-match result is discarded.

The replacement stores no event array. It maintains exact event, virtual, and
preamble counts plus two independent order-sensitive 64-bit stream hashes.
This gives constant storage, covers the complete stream, and reports no
capacity-based truncation. Fused behavior remains blocked until complete-stream
counts and both hashes match across the two cascades.

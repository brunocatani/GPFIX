# Fallout 4 VR Shadow Pipeline Reverse Engineering

**Status:** active  
**Primary binary:** FO4VR 1.2.72 local Ghidra database  
**Comparison binary:** local flat Fallout 4 Ghidra database

## Verdict vocabulary

- `CONFIRMED` — raw evidence matches the claim in identity and behavior.
- `PARTIAL` — the broad identity matches but material details differ.
- `DISPUTE` — raw evidence supports a materially different interpretation.
- `INCONCLUSIVE` — available evidence is insufficient.

## Central claim ledger

| Claim | Current verdict | Evidence needed |
|---|---|---|
| Every Fallout 4 shadow is rendered on one CPU core | DISPUTE as stated | FO4VR has four-way multithreaded accumulation when enabled, PPL preparation, and one submission thread; serial traversal and merge stages remain |
| Downtown Boston is slow primarily because of that serialization | INCONCLUSIVE | scene-scaling inputs plus CPU/GPU timing evidence |
| Reducing shadow distance improves performance | CONFIRMED architectural mechanism; runtime magnitude pending | exact stage timings and count slopes from a controlled distance sweep |
| Flat and VR use the same shadow architecture | PARTIAL | shared light families and high-level constraints are confirmed; layouts, result materialization, accumulator sizes, and task topology differ |

## Raw evidence log

Evidence is entered here before comparison with existing labels.

### Preflight

- FO4VR: function exists at `0x1429126C0`; database responds through
  `ghidra_fo4vr`.
- Flat: entry exists at `0x142937000`; database responds through
  `ghidra_fo4_flat` and exposes expected Steam and Win32 imports.

## Function findings

### FO4VR shadow object families

- `BSShadowDirectionalLight::BSShadowDirectionalLight` at `0x14290CC30`.
  Its vtable is `0x1430BED38`.
- `BSShadowFrustumLight::BSShadowFrustumLight` at `0x1429120E0`.
- `BSShadowParabolicLight::BSShadowParabolicLight` at `0x142915210`.
- `BSShadowLight::BSShadowLight` at `0x142931240`.
- `BSShadowLight` virtual function 13 at `0x142931520` resizes and
  initializes a shadow-entry array.
- The directional cascade producer is `0x14290DBD0`.
- The known focus-shadow producer is `0x1429126C0`.
- The high-level render coordinator is `0x142846D60`. Its direct caller is
  `0x14284E9E0`, which is called from the frame path at `0x140D87A80`.

These identities are based on recovered RTTI, constructors, vtables, and call
relationships. They are not inferred from visual behavior.

### Shadow task path

- `0x1428BC4B0` constructs and queues a render task of approximately `0x4C0`
  bytes. It prepares the task, locks the queue at owner `+0x50`, pushes a
  callable, unlocks, signals the condition variable at `+0x80`, and increments
  the queued count at `+0x90`.
- `0x1428AAC40` prepares the task/future and stores the result at task `+0x440`.
- `0x1428AB8A0` creates a Microsoft Concurrency/PPL asynchronous task whose
  callable reaches `0x1428AACB0`.
- `0x1428AACB0` selects a single-item path or a parallel path according to the
  work count at context `+0x430`.
- `0x1428ABFD0` is the recovered parallel helper. It calls
  `_CurrentScheduler::_GetNumberOfVirtualProcessors`, partitions the work,
  schedules a `_StructuredTaskCollection`, and waits with `_RunAndWait`.
- `0x1428AAE20` is the per-index worker. It obtains a render node from the
  context, performs readiness synchronization, calls virtual preparation and
  finalization methods, and writes the output into the result array at context
  `+0x420`.
- Task execution at `0x1428CB530` reaches `0x1428AABE0` and then
  `0x1428AA8D0`, which iterates prepared render nodes and calls the renderer
  functions at `0x142891040` and `0x142891300`.

The generic scene path at `0x14281E000` sorts its accumulated render groups,
flattens their node arrays, and constructs a task with the total node count.
That count reaches the PPL partitioner and permits intra-pass parallel work.

The shadow enqueue helper at `0x1428BC4B0` is materially different: every
shadow-map task calls `0x1428AAA30` with a fixed work count of `1`. Therefore:

- each map receives only one PPL preparation unit;
- multiple independently scheduled map futures can overlap on the PPL pool;
- preparation inside one shadow map cannot use the generic node partitioner;
- all completed map callables still pass through one submission thread.

This proves that FO4VR has multi-core render preparation, but its shadow path
uses much coarser parallel granularity than the ordinary scene path.

## Struct and container findings

- A shadow entry has a `0x110` byte stride. Witness 1 is the base resize and
  initialization function at `0x142931520`. Witness 2 is the directional
  constructor at `0x14290CC30`, which advances its entry loop by `0x110`.
- Directional entry pointers include two cameras at entry `+0x40` and `+0x48`,
  two shader accumulators at `+0x50` and `+0x58`, and a culling-process pointer
  at `+0xF8`.
- Each directional entry allocates one `BSCullingProcess`, one
  `BSPortalGraphEntry`, two `NiCamera` objects, and two
  `BSShaderAccumulator` objects.
- A frustum light uses one entry. A parabolic light uses one or two entries,
  selected by its construction mode. This is consistent with one-frustum and
  hemispherical local-light shadow families, but that semantic assignment is
  still provisional.

## Threading findings

### Confirmed parallel stage

The task path from `0x1428AB8A0` through `0x1428AACB0` and `0x1428ABFD0`
explicitly uses Microsoft PPL, queries the scheduler's virtual-processor count,
partitions render work, and schedules multiple structured tasks. The ordinary
scene path supplies multiple nodes. The shadow-map helper supplies exactly one
node per map. Separate shadow-map futures can run concurrently, but a single
map does not obtain intra-map partitioning from this mechanism.

### Confirmed serial coordinator work

`0x142846D60` contains serial loops over focus, directional, and local-light
containers. It invokes shadow producers and enqueues render tasks. The focus
loop calls `0x1429126C0`, invokes a shadow-light virtual function, and enqueues
at least two tasks through `0x1428BC4B0`. Later loops enqueue directional and
local-light work.

This serial coordination can still become the frame bottleneck when shadow
distance increases the number of candidate lights, objects, and passes.

### Directional object traversal and multithreaded accumulation

The exact pre-submission scaling mechanism is now recovered:

1. The frame path calls coordinator `0x142846D60` synchronously.
2. The coordinator calls directional-entry setup/collection function
   `0x14290D640` before it enqueues the later renderer callables.
3. `0x14290D640` loops the selected cascade mask, advances entries by the
   confirmed `0x110` stride, and selects the entry camera, culling process,
   and accumulators.
4. It calls `0x141D4CF30` with the selected shadow accumulator.
5. `0x141D4CF30` visits several scene-object collections. It first calls
   `0x141D4F0E0` for two collections, then loops a third collection and calls
   `0x141D4F490` for each block.
6. `0x141D4F0E0` and `0x141D4F490` contain serial nested loops over block and
   object counts. Accepted objects are delivered through accumulator virtual
   function `+0x160`.
7. `0x141D4CF30` checks the multithreaded-accumulation switch at
   `0x1428751D0`. When enabled, it brackets the traversal with
   `0x1428755C0` and `0x142875600`.
8. In capture state, accumulator virtual `+0x160` reaches `0x14281BD40`, sees
   accumulation state `1`, and calls `0x1428758C0`. That function appends an
   accepted-object job instead of doing the heavy accumulator work inline.
9. `0x142875600` schedules three workers and also calls worker loop
   `0x142875A70` on the coordinator thread. The workers atomically claim job
   indices and call the same accumulator virtual outside capture state.
10. The coordinator waits for the three worker events and merges results in
    `0x142875BA0`.

The accurate threading model is therefore:

```text
serial scene-block traversal and job capture
    -> four-way accepted-object accumulation
       (three worker jobs plus the calling thread)
    -> serial result merge
    -> later single-thread render submission
```

The active MO2 `Test` profile explicitly has
`bMultiThreadedAccumulation=1`, but the 2026-08-25 Phase 0 stage capture proved
that the private runtime gate at `0x146886C58` remains false. Current runtime
testing was using the fully serial fallback despite the INI value.

Getter `0x1428751D0` reads only that private byte. Setter `0x1428751C0` is its
only direct writer. Its sole direct caller is console toggle `0x140517FA0`.
Pool initializer `0x1428752D0` constructs both three-worker pools but does not
copy the INI setting into the runtime gate. The INI string exists in the
binary, but static and runtime evidence do not show it owning this byte.

The work scales at least with:

- the number of selected cascades;
- the number of scene blocks traversed;
- each block's object count;
- the number of objects accepted and captured into the worker-job array;
- the number of stereo accumulator paths executed by the VR branch.

This supplies a binary mechanism for the known shadow-distance sensitivity:
a larger directional frustum admits and visits more potential casters. It
increases serial classification/capture, parallel per-object work, serial
merge, and later submission. Exact stage shares and distance-to-object-count
scaling still require runtime counters.

`SHADOW_DISTANCE_SCALING.md` now maps the exact outer-query clamp, cascade-mask
threshold, and split-distance construction. The larger distance is consumed
before Umbra result processing and before pass generation; it is not only a
late shadow fade.

### Confirmed serial local/focus shadow collection

The shared shadow-light collection helper at `0x142931660` performs the same
class of work for non-directional entries:

- binds the entry camera, culling process, and accumulator at entry `+0x50`;
- optionally builds a temporary traversal context;
- walks the light's attached portal/object list at owner `+0x1B8`, count
  `+0x1C8`;
- calls `0x141D4CF30` to visit scene blocks and feed accepted objects into the
  accumulator.

The outer traversal and merge remain synchronous. Accepted-object accumulator
work uses the same four-way mode when multithreaded accumulation is enabled.
Local-light cost therefore scales with the number of shadowed lights, the
one/two entry count of frustum or parabolic lights, attached portal/object
lists, accepted geometry, and fixed worker/merge overhead.

### Stereo duplication question

In one VR directional branch, each selected cascade calls
`0x141D4CF30` twice in immediate succession: first with entry accumulator
`+0x50` at `0x14290D9C8`, then with accumulator `+0x58` at `0x14290D9DD`.
Another branch uses only `+0x50` at `0x14290DB8D`.

This confirms a mode-dependent two-accumulator traversal. Existing local
labels associate the two accumulators with stereo paths. It is not safe to
alias `+0x58` to `+0x50`: that would still execute the traversal twice and can
insert duplicate passes into one accumulator. A correct optimization must
either prove the accepted lists identical and share immutable results, or
perform one traversal that emits to two independent eye accumulators while
retaining eye-specific state.

Additional evidence narrows the relationship:

- directional virtual function at vtable offset `+0x30` is `0x142911060` and
  always returns `1`;
- base queued renderer helper `0x142931C50` uses that result to build one
  context from camera/accumulator `+0x40/+0x50` and a second context from
  `+0x48/+0x58`;
- producer `0x14290DBD0` writes the primary entry camera at `+0x40`;
- `0x14290F740` deep-copies the primary camera into secondary camera `+0x48`
  and manually copies its remaining projection/frustum fields;
- the copy is selected by frame-counter condition global `0x14689BA38`;
- both accumulators receive the same current world/camera owner pointer at
  accumulator `+0xF680`.

Thus the two contexts can use identical camera state on copied frames. Later
recovery disproved the simple independent-eye interpretation. The frame
coordinator updates them through a temporal schedule, and their accumulators
use different classification modes. See `SHADOW_TEMPORAL_PARTITIONING.md`.

The local Community Shaders `EnableSharedShadowMaps` reference patches the
secondary displacements from `+0x58` to `+0x50`, but it does not remove the
second call to `0x141D4CF30`. Static analysis therefore does not support its
claim that these two byte patches alone halve shadow-map render cost. They can
redirect both traversals to one accumulator while preserving both traversal
and dispatch sites. This is more severe than duplicate insertion alone:
primary mode `2` classifies and defers geometry, while secondary mode `1`
normally constructs passes for the complementary set.

### Corrected primary/secondary accumulator semantics

Directional collection `0x14290D640` sets primary accumulator field `+0xF6DC`
to mode `2` on a scheduled update frame or mode `3` otherwise. Mode `3` skips
the primary traversal. Secondary accumulator `+0x58` is constructed with mode
`1` and is always traversed.

Accumulator callback `0x14281BD40` proves that mode `2` does not perform the
normal pass-building call. It compares geometry state through `0x141C0F240`,
sets or clears shader-property bit 53, and retains selected geometry in the
array at accumulator `+0xF6C0`. Mode `1` performs normal pass construction only
when bit 53 is clear. Finalizer `0x14281BF40` processes the retained primary
list separately. The engine therefore partitions geometry across the two
paths.

### Queued directional depth composition

Directional vfunction 12 at `0x14290D500` enters queued renderer
`0x142931C00` / `0x142931C50`. Its callables prove this resource graph:

```text
setup callable 0x142932720
  -> bind/optionally clear entry +0x68 (ID 0x10), same cascade slice
  -> primary preparation/render task

composition callable 0x1429327C0
  -> when rotation due: swap entry +0x64 and +0x68
  -> CopySubresourceRegion completed primary +0x64 (ID 0xF)
                           to composite +0x60 (ID 0xE)
  -> bind composite ID 0xE without clear
  -> secondary preparation/render task
  -> cleanup callable
```

Target `0x10` is cleared only at the start of a new primary update interval;
later interval frames continue the primary build without clearing. At the
rotation boundary it becomes completed-primary role `0xF`, while the previous
`0xF` becomes the next in-progress `0x10` target. The complete `0xF` slice is
copied to `0xE` before secondary depth is drawn on top.

Copy wrapper `0x141DBAC50` and lower wrapper `0x141DBCE80` resolve the two
depth resources and call device virtual method `+0x170` with the exact
source/destination subresource signature of `CopySubresourceRegion`.

This is additional proof that the dual path is temporal partitioning, not two
eye maps. It also identifies a VR-only full-slice GPU copy cost that flat FO4's
single directional target does not have.

Frame coordinator `0x142846D60` sets update-due state `0x14392D0A0` from the
current and scheduled frame counters. It advances the next update by
`max(1, 0x14391FE08)`. On the frame before that update, state `0x14689BA38`
causes `0x14290F740` to copy primary camera state to the secondary camera and
`0x1429327C0` to swap resource IDs `+0x64/+0x68`. This is temporal resource
rotation, not direct proof of an eye copy.

### Shared precomputed query across cascades

`0x142842E60` constructs one shadow-visibility parameter block containing the
directional light, full selected cascade mask, distance, and scene arrays. It
resizes an array of `0x180` culling contexts, copies each selected cascade
camera into its indexed context, and calls `0x14277D010` once. Per-cascade
packed traversal happens later in `0x14290D640`/`0x141D4CF30`.

Thus multi-cascade fusion should preserve the existing shared Umbra query and
change result materialization/pass expansion. Running independent visibility
queries would regress the architecture.

### Unresolved execution boundary

The queue owner is a single `RenderSubmissionThread` instance:

- initialization at `0x1428BBA10` allocates one `0xB0` byte `BSThread`, assigns
  the `RenderSubmissionThread` vtable, initializes its queue, stores it in
  global `0x14689B418`, and starts it;
- its thread entry is vfunction 2 at `0x1428BB990`;
- the entry calls the queue-drain loop at `0x1428C97F0`;
- the wait/pop helper at `0x1428C9AF0` locks the queue, waits on its condition
  variable when empty, and obtains the next callable;
- `0x1428C97F0` invokes queued callables one after another on that one thread.

This is direct proof of a single render-submission consumer. Upstream task
preparation is parallel, but all queued renderer callables are serialized at
this boundary. The remaining question is which shadow costs occur before the
queue and which occur inside its callables.

An additional partition count at global `0x14391FE08` is initialized to `3`.
Accumulator helper `0x14281BF40` divides pending passes by this count, and the
directional producer `0x14290DBD0` also consumes it. This is another compiled
three-way boundary before final submission.

## Cross-binary comparison

### Object-layout differences already confirmed

Flat Fallout 4 is not a byte-for-byte version of the FO4VR shadow subsystem:

| Boundary | FO4VR | Flat Fallout 4 |
|---|---:|---:|
| Directional entry stride | `0x110` | `0xF0` |
| Directional constructor | `0x14290CC30` | `0x1428CA1B0` |
| Frustum constructor | `0x1429120E0` | `0x1428D9280` |
| Parabolic constructor | `0x142915210` | `0x1428DA760` |
| Base resize function | `0x142931520` | `0x1428C9460` |
| Directional vtable entries recovered | 17 | 16 |

The flat directional constructor allocates `0xF0`-stride entries. Its base
resize function also advances by `0xF0`, which supplies two independent stride
witnesses. Flat uses much smaller `BSShaderAccumulator` allocations (`0x590`
observed) than FO4VR (`0xF6E0` observed). The VR object carries extra renderer
state and two temporal-partition accumulator/camera paths per directional
entry.

Flat directional cascade setup is concentrated in the very large directional
virtual function at `0x1428CACC0`. FO4VR instead separates major work into the
producer at `0x14290DBD0`, shared base helpers, renderer tasks, and the
`RenderSubmissionThread` queue. No flat equivalent of the FO4VR submission
thread has yet been identified. The claim that both executables have the same
shadow architecture is therefore `DISPUTE` if “same” means identical task and
layout topology; the high-level shadow-light families remain shared.

One local-light bottleneck is shared: flat parabolic culling at `0x1428DB460`
and FO4VR parabolic culling at `0x142915FA0` each reuse one global mutable
`BSParabolicCullingProcess`. Their global addresses and layouts differ, but
both serialize per-light scene/portal traversal around one process owner.

### VR temporal directional path

FO4VR directional entry processing at `0x14290D640` separately accesses the
entry accumulators at `+0x50` and `+0x58`. It loops selected cascade bits and
routes both paths into the VR rendering flow. Further recovery proves that
mode `2` classifies and defers one geometry partition, while mode `1` builds
normal passes for the complementary partition. Frame counters control when
the primary path runs and when camera/resource state is copied and swapped.
The earlier left/right-eye label is rejected.

The directional cascade producer uses the camera's combined/cyclopean frustum
record, as established in `PITCH_DEPENDENT_SHADOWS.md`. That matters for
stereo coverage, but it does not make the two accumulator objects duplicate
eye maps. The high-value VR target is one traversal that reproduces the exact
temporal partition without a shared transient object flag.

## Precomputed shadow visibility

- `BSPrecomputedVisibility::MultiCellVisibilityData::DoQuery` is recovered at
  `0x14277D010`.
- Owner initialization at `0x14277BE20` creates named visibility pools.
- `VisibilityShadowQuery` and its result-processing pool are hard-coded to
  five workers.
- The query stores exactly five shadow-result slices.
- Large slices are divided into five `ShadowSplitJob` chunks; small slices use
  one job.
- `ShadowSplitJob` vtable is `0x1430A3B78`; execution reaches
  `0x14277EFD0`.
- Result processing uses a shared per-object visibility-bitset lock, with a
  spin then `Sleep` contention path.

This confirms that stock FO4VR performs precomputed shadow visibility work in
parallel. It also confirms fixed five-worker and lock-contention limits that
prevent clean scaling to a 32-thread CPU.

### Flat visibility comparison

Flat Fallout 4 initializes the same subsystem at `0x1427AD730`:

- `VisibilityQuery` uses four workers;
- `VisibilityShadowQuery` uses hard-coded pool parameters `5, 5`;
- the flat data model contains four general query slices and five shadow
  slices.

The fixed five-way shadow visibility design is therefore inherited from flat
Fallout 4 rather than introduced only by VR. FO4VR adds further stereo/render
work around an already narrow flat-era visibility architecture.

Flat query coordinator `0x1427AE4B0` gives the independent execution detail:
five `0x19038` worker contexts are initialized, workers `1..4` are scheduled
through `MultiCellVisibilityData::LaunchShadowQueryFn` at `0x1427AFE70`, and
the caller thread runs `Umbra::QueryExt::queryStaticShadowCasters` at
`0x1428B5920`. After the event wait, the coordinator serially walks and
deduplicates all five result arrays. Each worker appends accepted objects to
private `0x2008` pages through the object-arena reserve helper at `0x1427B5E70`;
each `0x10` record means one page holds 512 records. This append helper has no
lock.

The complete flat result path is not lock-free. Accepted-object helpers can
enter `BSPreCulledObjects::TrackVisibility` at `0x142809CE0`, which takes the
reentrant lock at `0x1467222F0` around a
shared object-to-callback lookup and pending-notification insertion.
`0x14280AAB0` is the later callback walker. Thus flat and VR share a narrow
fixed worker width and a shared-object synchronization boundary, but flat does
not expose the same upstream packed-context representation as VR.

Flat dynamic shadow candidates use a second fixed-width boundary.
`BSDynamicObjectQueryManager::ExecuteQuery<Umbra::ShadowCullerExt>` at
`0x14286F7B0` schedules three worker queues, waits, merges, and resets one
global mutable manager. Thus static Umbra query width, dynamic-object query
width, and later render accumulation are distinct scheduling domains.

Flat `BSShadowDirectionalLight::AccumulateFromLists` at `0x1428CA7D0` consumes
the completed frame query through
`BSPreCulledObjects::AddToShadowCullingGroup` at `0x14280A160`. The latter
serially resolves pre-culled shadow IDs and paged object records into one
`BSCullingGroup`. `AccumulateFromLists` then walks each `0xF0` directional
entry, installs its clip planes, and calls `BSCullingGroup::AccumulatePasses`
at `0x141CCD520`. Flat therefore shares the expensive pattern of one upstream
candidate set followed by repeated per-cascade accumulation, but it expresses
that pattern through one common culling group rather than FO4VR's packed
per-cascade contexts.

## Corrections and audit trail

- Initial claim: every shadow is rendered on one CPU core.
- Blind result: `DISPUTE` as a total-pipeline claim. FO4VR contains direct
  multi-core partitioning in its renderer task path.
- Refined result: `PARTIAL` if the claim is interpreted as final render
  submission. FO4VR creates one `RenderSubmissionThread` and it executes its
  queue serially.
- Narrowed hypotheses retained for testing:
  - shadow selection and high-level light iteration are serial;
  - some caster traversal can be serial before PPL partitioning;
  - final graphics-command submission can have one consumer;
  - downtown can be CPU-bound on one serial stage even when other stages use
    several cores.
- New confirmed limitation: the shadow enqueue path fixes the generic PPL work
  count at one, while the ordinary scene path supplies a variable node count.
- Correction after deeper worker tracing: directional block/object traversal
  and job capture are serial, but accepted-object accumulator work is not
  wholly serial when `bMultiThreadedAccumulation` is enabled. Bethesda uses
  three scheduled workers plus the calling thread, followed by a serial merge.
- The remaining confirmed serial boundaries are collection traversal, job
  capture, result merge, high-level coordination, and final submission.

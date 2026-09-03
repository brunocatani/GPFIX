# Fallout 4 VR and Flat Shadow Architecture Comparison

**Primary authority:** FO4VR local executable and Ghidra database  
**Comparison authority:** flat Fallout 4 local executable and Ghidra database  
**Status:** static comparison; runtime performance ownership still requires the
Phase 0 profiler

## Executive result

Flat Fallout 4 and FO4VR share an old, fixed-width visibility architecture and
several shadow-light families. They do not share one byte-compatible shadow
implementation. FO4VR adds a much larger accumulator, two directional temporal
partitions, stereo camera state, renderer tasks, and one ordered submission
thread.

Consequently:

- visibility lock removal and pool modernization are conceptually portable;
- private parabolic culling contexts are conceptually portable;
- the FO4VR directional traversal fusion is VR-specific;
- all hooks, object layouts, offsets, and scheduling changes require separate
  flat and VR implementations;
- FO4VR must be implemented and validated first.

## Verified comparison matrix

| Boundary | FO4VR | Flat Fallout 4 | Consequence |
|---|---|---|---|
| General visibility workers | fixed four | fixed four | shared old-width design |
| Shadow visibility workers/slices | fixed five/five | fixed five/five | inherited bottleneck |
| Visibility owner initialization | `0x14277BE20` | `0x1427AD730` | separate hooks |
| Directional entry stride | `0x110` | `0xF0` | no shared layout patch |
| Directional setup | split producer/collector/task flow | monolithic `0x1428CACC0` | different scheduling architecture |
| Directional accumulators | primary `+0x50`, secondary `+0x58` | one recovered accumulator at `+0x48` | VR temporal fusion is specific |
| Directional depth resources | composite `0xE`, completed primary `0xF`, in-progress primary `0x10`, slice at `+0x6C` | one shadow-array target ID `6` at entry `+0x50`, slice at `+0x54` | VR temporal copy/rotation is specific |
| Accumulator allocation | approximately `0xF6E0` | `0x590` | no cross-binary worker-state reuse |
| Final caster/pass collector | `0x14281C730` | `0x14282D800` | shared contract, different layouts and property virtual slots |
| Effective object caster gate | app-culled bit 0 clear and inverted no-shadow bit 40 clear in `0x1427E05F0` | same tests in `BSPreCulledObjects::AddToShadowCullingGroup` `0x14280A160` | shared `NiAVObject::ShadowCaster()` contract |
| Special group collector | `BSInstanceGroup` | `BSInstanceGroup` plus `NVFlex::DebrisInstanceGroup` | flat Flex path is not portable to VR |
| Decal property | rejected by collector | rejected by collector | shared exclusion |
| Parabolic culling | global mutable process at `0x14689B6A0`, user `0x142915FA0` | global mutable process at `0x1467334B0`, user `0x1428DB460` | shared serialization pattern |
| Submission consumer | one `RenderSubmissionThread` recovered | no equivalent recovered | VR-specific ordered queue contract |

### Corrected shared accumulation topology

Flat Fallout 4 also uses the fixed three-workers-plus-caller accumulation
pattern. This is not VR-specific.

`BSCullingGroup::AccumulatePasses` at `0x141CCD520`:

1. checks multithreaded accumulation at `0x142860580`;
2. begins accepted-job capture at `0x1428608F0`;
3. serially traverses the culling-group collections;
4. dispatches and joins at `0x142860930`;
5. repeats this complete operation once per directional cascade from
   `BSShadowDirectionalLight::AccumulateFromLists` at `0x1428CA7D0`.

Flat dispatch `0x142860930` schedules exactly three worker callbacks, runs
worker `0x142860CA0` on the calling thread, waits for exactly three events,
then serially replays results through `0x142860DB0`. Jobs are claimed one at a
time through one shared atomic index. This is the same utilization ceiling and
barrier shape as VR’s `0x142875600`, `0x142875A70`, and `0x142875BA0`, with
different records, helpers, and global state.

The final collectors remain different:

- VR collector `0x14281C730` accepts an explicit output lane and appends into
  a 69-column accumulator layout through `0x1428206D0`;
- flat collector `0x14282D800` has no lane argument and appends through
  `0x1428809B0` into its smaller accumulator contract.

Therefore the scheduler diagnosis is portable, but the low-serial lane replay
design is directly available only in VR’s recovered storage. Flat requires a
separate output-sharding design rather than copying the VR lane expansion.

## Shared inherited limits

Flat visibility owner constructor `0x1427AD730` creates:

- `VisibilityQuery` with four workers;
- `VisibilityShadowQuery` with five workers and five result slices;
- four large general-visibility worker contexts;
- five large shadow-result worker contexts.

FO4VR retains the same four/five width. This proves that the narrow visibility
front end was inherited, not introduced by VR. Raising one immediate is not a
complete fix because the worker objects, result slices, job partitioning,
events, loops, merge state, and lock ownership are fixed together.

Both binaries also serialize parabolic local-light culling through one global
mutable process. The production design in both cases is per-job or per-worker
culling state with immutable light inputs, not concurrent calls into the
global process.

Both binaries use the effective `NiAVObject::ShadowCaster()` state before
ordinary pass generation. That test is an inverted bit 40 in the NiAVObject
flags, together with the app-culled bit 0 test. Shader-property
`kCastShadows` alone is not a sufficient runtime classifier for an overhaul.

## FO4VR-specific cost added around the inherited core

FO4VR directional entries carry two camera/accumulator partitions. On an
update frame, mode 2 classifies/defer-routes geometry through the primary
accumulator and mode 1 builds the complementary normal partition through the
secondary accumulator. On non-update frames, mode 3 and the secondary path
preserve the temporal scheme.

This means the apparent duplicate directional work is not a pair of eye maps
and cannot be removed by pointer aliasing. The valid optimization is to load
each candidate once, compute the same routing result, and emit both required
partitions while retaining exact temporal/resource behavior.

FO4VR also routes renderer callables through one submission consumer. CPU
preparation can be widened, but D3D11 immediate-context submission must stay
owned and ordered. The route to high-core use is therefore immutable parallel
preparation plus less final work, not many threads calling the immediate
context.

The queued directional renderer also adds a VR-only depth composition cost.
It incrementally builds primary depth in target `0x10`, rotates completed
primary depth into target role `0xF`, copies the complete `0xF` cascade slice
into composite target `0xE`, and renders the secondary partition on top.
Flat directional construction stores only
`QShadowMapArrayDepthStencil()` target ID `6` at entry `+0x50` and the cascade
slice at `+0x54`; it does not contain the same three-target temporal contract.

Therefore a flat optimization cannot assume the VR full-slice copy exists,
and a VR optimization cannot remove it by copying flat's single-map path. The
VR secondary partition and multi-frame primary build must first be represented
exactly.

## Portability of proposed overhaul stages

| Proposed stage | FO4VR | Flat | Portability verdict |
|---|---|---|---|
| Atomic/private visibility dedup | required | likely required | shared design, separate proof/hooks |
| Private object-plus-cascade result shards | required | flat workers already own private paged result streams; later shadow materialization remains separate | VR first; do not assume flat layout |
| Directional multi-cascade fused traversal | high value | different producer topology | VR-specific implementation |
| Primary/secondary temporal fusion | high value | no same dual path | VR-only |
| Private parabolic culling processes | high value | high value | shared design |
| Stable linear portal dedup | high value | inspect separately | algorithm portable, hooks separate |
| Conservative light-space occlusion | high value | high value | math portable, scene adapters separate |
| Static/dynamic shadow depth composition | later | later | concept portable, invalidation separate |
| Ordered draw packet preparation | required | possible | renderer ownership differs |
| Tiled deferred lighting | gated path recovered | inspect separately | not a shadow-map generation fix |

## Implementation rule

No address, class size, entry stride, accumulator layout, worker-context size,
or queue contract may be copied between binaries. Share only pure algorithms
and data contracts that have binary-specific adapters. FO4VR remains the first
target because stereo union coverage, temporal partitioning, and submission
ownership create stricter correctness requirements.

## Flat visibility-result path

Flat query coordinator `0x1427AE4B0` independently confirms five shadow
workers. Each worker owns one `0x19038` result context. The coordinator starts
workers `1..4` through
`MultiCellVisibilityData::LaunchShadowQueryFn` at `0x1427AFE70`, executes the
caller-thread share through
`Umbra::QueryExt::queryStaticShadowCasters` at `0x1428B5920`, waits for the
worker event, and then serially walks and deduplicates the result arrays.

The result context is not the FO4VR packed `0x180` cascade context. Its local
accepted-object stream uses `0x2008`-byte pages. Helper `0x1427B5E70` advances
the current page by `0x10` bytes per record and links a new page after 512
records. The exact PDB symbol is
`BSTObjectArena<BSPreCulledObjects::ObjectRecord,...,512>::Reserve`. It contains
no lock or atomic operation. Recursive processor `0x1427B28D0` is the
`Umbra::ShadowCullerExt` specialization of `GatherVisible3D_Recursive` and
writes into the worker-owned stream. `0x1427B2210` is the parallel
`Umbra::OcclusionBuffer` specialization.

Flat still has shared synchronization after an object is accepted. Helpers
`0x1427B09D0`, `0x1427B0AA0`, `0x1427B1730`, `0x1427B1890`, `0x1427B17E0`, and
`0x1427B1940` can call `0x142809CE0`, whose exact symbol is
`BSPreCulledObjects::TrackVisibility(NiAVObject*)`. It acquires the reentrant lock
at `0x1467222F0`, searches a shared object-to-callback table, and, when the
object is registered, inserts its key into a shared pending-notification set.
`0x14280AAB0` later walks the callback tables and invokes each callback. Thus
every accepted object can pay the lock and lookup even though only registered
objects enter the pending set.

### Blind comparison verdict

| Claim | Verdict | Evidence |
|---|---|---|
| Flat has the same five-worker shadow visibility width as VR | `CONFIRMED` | `0x1427AD730`, `0x1427AE4B0` |
| Flat worker results use the VR `0x180` packed cascade layout | `DISPUTE` | flat uses five `0x19038` contexts and private `0x2008` pages |
| Flat has a byte-equivalent of VR materializer `0x1427E0760` | `INCONCLUSIVE` | no equivalent recovered; current evidence shows a different upstream representation |
| Flat accepted-object processing is lock-free end to end | `DISPUTE` | private append is lock-free, but `0x142809CE0` serializes callback lookup and pending notification |
| `0x1428B5920` merges five worker results | `DISPUTE` | PDB and call contract identify it as caller-thread `queryStaticShadowCasters`; merge/dedup follows the wait |

## Flat dynamic-object shadow query

The flat symbol map also separates static and dynamic candidates:

- `0x14286E560`: `BSDynamicObjectQueryManager::QEnabled`;
- `0x14286E910`:
  `BSDynamicObjectQueryManager::ExecuteQuery_ShadowCullerExt`;
- `0x14286F7B0`:
  `BSDynamicObjectQueryManager::ExecuteQuery<Umbra::ShadowCullerExt>`.

When the manager is enabled, the shadow specialization initializes shared
manager state, schedules a fixed three-way worker set, waits on one event,
merges object results, and clears the global active state. This is a second
narrow pool around dynamic candidates, separate from the five-way static
Umbra query. The global mutable manager prevents overlapping independent
queries even before final renderer submission.

## Flat post-Umbra directional conversion

The later flat conversion is now recovered. Exact PDB symbols establish this
chain:

```text
DrawWorld::DoUmbraQuery                              0x14284F1D0
  -> MultiCellVisibilityData::DoQuery                0x1427AE4B0
  -> QPreCulledShadowIDs / QPreCulledShadowObjects   global frame results

BSShadowDirectionalLight::AccumulateFromLists       0x1428CA7D0
  -> BSPreCulledObjects::AddToShadowCullingGroup     0x14280A160
  -> BSCullingGroup::SetClipPlanes                   0x141CCC7E0
  -> BSCullingGroup::AccumulatePasses                0x141CCD520
```

`AddToShadowCullingGroup` first serially walks the pre-culled shadow ID array,
resolves each ID through `BSPreCulledObjects::Get3DForID` at `0x14280A5E0`,
checks object flags, and adds accepted objects to one `BSCullingGroup`. It then
serially walks the paged `ObjectRecord` arena and adds qualifying direct object
records to the same group.

`AccumulateFromLists` then loops every directional entry with stride `0xF0`.
For each entry it installs that cascade's camera and clip planes and calls
`BSCullingGroup::AccumulatePasses` for the entry accumulator. The pre-cull
query is shared, but pass accumulation is repeated cascade by cascade.

This closes the earlier flat materialization question:

- flat does not use FO4VR's upstream `0x180` packed cascade contexts;
- it converts the shared pre-cull result into one common `BSCullingGroup`;
- it then applies each cascade to that common group serially;
- a portable overhaul can share the idea of one object-to-output mask and one
  fused traversal, but not the existing data layout or hook.

## Legacy shadow-map array copy

Both binaries construct `BSImagespaceShaderCopyShadowMapToArray`, but their
render contracts are not byte-identical:

- FO4VR render method `0x1427DA730` binds source target ID `6`, publishes to
  target ID `7`, reads the destination slice at parameter `+0x88`, and passes
  an additional VR render argument to the draw helper.
- Flat render method `0x1428042B0` has the same scratch-to-array algorithm but
  binds source target ID `5` and uses the flat three-argument effect contract.

This is architectural parity, not address or target-ID parity. In VR, every
recovered normal range and direct imagespace dispatcher excludes the effect's
manager index `0x4F`. Runtime instrumentation is required before this legacy
copy can be counted as a live optimization target.

## Instance-group record layout

Both executables cap one `BSInstanceGroup` at 150 live records, but the record
layouts are not portable:

| Binary | Group record area | Record stride | Capacity | Live count |
|---|---:|---:|---:|---:|
| FO4VR | `+0x1C0`, size `0x3840` | `0x60` | 150 | `+0x3A00` |
| Flat | `+0x180`, size `0x5460` | `0x90` | 150 | `+0x55E0` |

VR records contain one affine transform plus instance material values. Flat
records carry a larger transform/state payload. Both instance-group pass
builders eventually issue one indexed-instanced draw per returned pass, but
their group, property, source-array, record, and live-count offsets require
separate adapters.

## Community Shaders reference verdict

The local FO4VR Community Shaders `native_shadows` implementation does not
optimize CPU shadow-map generation. Its verified work:

- expands directional cascades from two to four;
- forces shadow distance, resolution-dependent quality state, cascade blend,
  and orthographic filter settings;
- re-enables the dormant 8x8 tiled deferred-lighting path;
- extends the renderer arrays, masks, and safety contracts required by four
  cascades.

Tiled deferred lighting can reduce GPU lighting and shadow-sampling work in
many-light scenes. It does not reduce visibility queries, caster traversal,
pass construction, shadow-map task preparation, or D3D draw submission.
Four-cascade expansion can increase those CPU and GPU costs. Therefore the
Community Shaders code is useful as an exact patching and renderer-state
reference, but it contains no scheduler, cache, culling, batching, or caster
generation optimization to transplant into the performance overhaul.

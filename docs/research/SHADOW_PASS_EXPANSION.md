# Fallout 4 VR Shadow Pass Expansion and Bucketing

**Status:** mode-16/17 accumulator handler recovered; shader/material bucket
semantics remain partly unnamed

## Shared shadow handler

Shader-handler table initialization in `0x1427F4800` assigns accumulator modes
`0x0F`, `0x10`, and `0x11` to function `0x14281C730`.

- ordinary local frustum accumulators use mode `0x0F`;
- directional and focus accumulators use mode `0x10`;
- parabolic accumulators use mode `0x11`;
- all three modes therefore share the same pass-expansion code;
- the mode value still affects a special geometry lookup path.

## Per-object work

For each accepted geometry/property pair, `0x14281C730`:

1. rejects property flag `0x04000000`;
2. obtains a linked render-pass list from shader-property virtual `+0x170`, or
   from special helper `0x1428D8630` for one geometry class;
3. writes the current frame counter to property field `+0x60`;
4. walks every linked pass through pass `+0x40`;
5. calls `0x142813740` for per-pass object/update state;
6. reads pass category byte `+0x4C` and pass metadata `+0x48`;
7. appends the pass into an accumulator bucket.

The bucket address is:

```text
accumulator + 0x620 +
((passCategory * 0x45) + outputIndex) * 0x18
```

There are `0x45` (`69`) output slots per pass category. Each bucket record is
`0x18` bytes. This supplies a concrete source of per-object CPU work and
memory writes after visibility acceptance.

Stock shadow finalization uses only the first four output slots:

- slot `0`: coordinator/direct work;
- slots `1..3`: the three dynamic-shadow-object workers.

Finalizer `0x14281E400`, merge `0x14281ED80`, and cleanup `0x14281ECB0` all
hard-code the four-slot range from category base `+0x620` through exclusive
end `+0x680`. The remaining reserved columns do not make the stock pool wider.

The merge allocates one pointer array, reverse-fills it from the four lane
lists, and sorts it through `0x142823C70`. Its comparison order is pass
`+0x08` ascending, then pass `+0x48` descending. Fully equal keys retain the
order presented after reverse fill. A wider-lane design must reproduce this
order and replace all three four-slot boundaries together.

## Per-pass update helper

`0x142813740` switches renderer TLS mode, reads pass-object state at `+0x180`,
and can call `0x141DABC60(object, currentFrame)`. In the shadow handler it is
called with null copy destinations and size zero, so its relevant effect is
the frame update, not the two guarded `memcpy_s` operations.

The same geometry can appear in several cascades or local lights. The called
object update may internally short-circuit on the frame stamp, but the helper
and linked-list traversal still repeat.

### Worker/merge duplicate update call

The exact duplicate boundary is now recovered.

- Worker `0x142875A70` invokes accumulator virtual `+0x160` for each captured
  job.
- Shadow handler `0x14281C730` walks its linked pass list and calls
  `0x142813740` before appending every generated pass record to the worker's
  private bucket grid.
- Serial merge `0x142875BA0` walks the worker job records in original job
  order.
- For every generated first-stream pass record it calls merge helper
  `0x14281E760`.
- `0x14281E760` calls `0x142813740` again, then appends the same pass record to
  the destination accumulator bucket.

`0x142813740` switches TLS mode to `0x18`, resolves pass state at
`passGeometry +0x180`, and calls `0x141DABC60` when that state exists and has a
nonzero element count. Its copy destinations are null in both worker and merge
calls.

`0x141DABC60` compares state frame stamp `+0xBC` with current frame
`0x1465A2B48`. Buffer allocation/copy and the object update occur only when the
stamp differs. Therefore the merge normally does not repeat buffer generation,
but it still performs:

- TLS reads/writes;
- state pointer and element-count reads;
- `GetCurrentThreadId`;
- reentrant spinlock acquire/release at state `+0x58/+0x5C`;
- frame-stamp comparison;
- function-call overhead.

This cost is paid once per generated first-stream pass record on the serial
merge thread.

### Exact merge fast path

For a worker-generated merge record:

1. read the geometry state pointer at `+0x180`;
2. if it is null or its element count `+0x38` is zero, append directly, matching
   the stock no-op branch;
3. if its frame stamp `+0xBC` equals the captured shadow frame generation,
   append directly;
4. otherwise call stock `0x142813740`, then append;
5. count every fallback and compare it against expected zero after the worker
   barrier.

The worker barrier in `0x142875600` completes before `0x142875BA0`, so the
worker-side call precedes merge. The fallback preserves correctness if an
unsupported handler creates a record without performing the expected update
or if the frame generation changes unexpectedly.

This is safer than deleting the merge call unconditionally. It also provides
runtime evidence: a nonzero fallback rate identifies a hidden ownership case
before broader pass caching is attempted.

The same stamp-first check can avoid the lock on repeated worker-side pass
nodes whose state is already current. Keep the stock helper for the first
update. An aligned 32-bit stamp read is sufficient for the fast rejection;
unknown or changing state uses the stock path.

Multithreaded accumulation repeats part of this work. Worker handler
`0x14281C730` calls `0x142813740` before appending a pass to its private
accumulator. Serial merge helper `0x14281E760` calls `0x142813740` again before
appending that same pass to the destination bucket. The second call may be an
intentional publication/TLS boundary, so it is not yet classified as
redundant. Instrument the inner update `0x141DABC60` and its frame-stamp result
before removing it.

## Final pass-to-draw expansion

The renderer boundary after shadow task preparation is now recovered.

### Task range dispatcher

`0x1428AA8D0` waits for the prepared task, then consumes sorted ranges. For
each range it selects one of two paths:

1. **ordinary render-pass path:** call `0x142891040` for every pass and finish
   the active shader through `0x142891300`;
2. **bulk prepared-packet path:** bind the range resources and call
   `0x141D97AA0` for the complete packet range.

The ordinary path performs shader/state setup and calls geometry dispatcher
`0x1428909C0`. The bulk path performs extensive state-difference tracking, but
still iterates every prepared packet serially.

### Ordinary geometry dispatcher

`0x1428909C0` switches on `BSGeometry::RUNTIME_DATA::type` at VR offset
`+0x198`. Recovered important cases are:

| Type | Verified geometry | Draw expansion |
|---:|---|---|
| `0x03` | `BSTriShape` | one indexed renderer draw method for the pass |
| `0x05` | `BSMeshLODTriShape` family | selected LOD range; merge-instanced variant can change the range |
| `0x06` | `BSLODMultiIndexTriShape` | handled through prepared/special pass data rather than the ordinary direct switch body |
| `0x07` | `BSMultiIndexTriShape` | handled through prepared/special pass data rather than the ordinary direct switch body |
| `0x08` | `BSSubIndexTriShape` | indexed sub-range helper |
| `0x0A` | `BSMultiStreamInstanceTriShape` | sort active internal segment records and issue one renderer draw method per active segment |
| `0x0F` | `BSCombinedTriShape` | bind combined buffers and issue one indexed renderer draw method for the pass |

The lower interface is now identified exactly. D3D initialization
`0x141D9BC60` stores the created immediate `ID3D11DeviceContext` pointer in
`0x146235AB0`. The vtable slots used by the recovered draw helpers are:

| Context vtable offset | D3D11 method |
|---:|---|
| `+0x60` | `ID3D11DeviceContext::DrawIndexed` |
| `+0x68` | `ID3D11DeviceContext::Draw` |
| `+0xA0` | `ID3D11DeviceContext::DrawIndexedInstanced` |
| `+0xA8` | `ID3D11DeviceContext::DrawInstanced` |

The profiler can intercept these exact methods only during a known shadow task
scope and attribute every draw to its map, pass, geometry, and packet range.

### `BSInstanceGroup` draw contract

Pass helper `0x1428D8630` reads the logical instance count at group `+0x3A00`.
For every returned shader pass it:

- attaches the group geometry;
- allocates a `0x3860` byte per-pass group block when absent;
- stores the logical instance count at group block `+0x10`;
- copies `instanceCount * 0x60` bytes of instance records to group block
  `+0x20`.

At execution, `0x1428D8940` uploads that block and calls `0x142891190`.
`0x142891190` binds the pass and calls `0x141D8ECA0` once with the logical
instance count. The lower helper performs one
`ID3D11DeviceContext::DrawIndexedInstanced` call.

Therefore one `BSInstanceGroup` pass is one final instanced draw-method call,
not one call per logical instance. An overhaul must preserve this existing
win.

The group has fixed capacity for 150 FO4VR records: its `0x3840` byte record
area begins at `+0x1C0`, each live record is `0x60` bytes, and accepted count
is stored at `+0x3A00`. Builders `0x1428D7BD0`/`0x1428D7F90` populate live
world-transform and per-instance material values before pass expansion.
Flat Fallout 4 uses a different group size and record layout; this capacity
and stride are VR-only.

### `BSCombinedTriShape` draw contract

For type `0x0F`, `0x1428909C0` binds the combined geometry buffers and calls
`0x141D8EB40` once. That helper performs one `DrawIndexed` call, or the
instanced variant when the renderer's dual-instance flags request it, using
the pass triangle count and index offset.

Thus one combined shadow pass normally becomes one draw-method call. A combined
geometry can still create several passes before this boundary, so a combined
group is not guaranteed to be one draw per shadow output.

### Bulk prepared-packet draw ranges

`0x141D97AA0` is a serial state-sorted packet consumer. It compares and updates
shader, raster, texture, buffer, and constant-buffer state for each packet.
Final helper `0x141DA51E0` reads a draw-range count byte at packet `+0x0C` and
loops that many times. Each iteration issues one `Draw`, `DrawIndexed`,
`DrawInstanced`, or `DrawIndexedInstanced` call according to packet/index and
renderer-instance state.

The bulk path therefore reduces redundant state changes. It is not a general
multi-draw submission. One prepared packet can still emit several driver draw
calls.

### Confirmed multiplicity

```text
accepted object/group
    -> zero or more linked BSRenderPass nodes
        -> one prepared packet or ordinary pass execution
            -> zero, one, or several renderer draw-method calls
```

The profiler must count every boundary independently. Pass count alone cannot
estimate draw-call cost.

## Optimization opportunities

### 1. Fused classification before pass expansion

Do not expand a geometry's linked pass list separately during every scene
walk. Classify output masks first, then load the pass list once and append each
pass to every selected output shard. This preserves pass identity while
reducing virtual calls and linked-list pointer chasing.

### 2. Frame-local pass descriptor cache

Cache immutable pass-list descriptors by geometry/property generation for the
current frame. The cache stores pass pointers, category, metadata, and required
update owner. It does not cache final map constants or world transforms.

Invalidate on shader-property/pass-list generation changes. Do not retain
transient pass pointers beyond their proven lifetime.

### 3. Structure-of-arrays output shards

Workers can write pass pointer, category, metadata, original job index, and
output mask into contiguous arrays. A deterministic merge then appends to the
stock `0x18` buckets in original job/pass order.

### 4. Compatible draw batching

After exact pass expansion, group only passes with identical shadow shader,
material/alpha state, geometry representation, cull state, map, and constants.
Static opaque and repeated identical meshes are the first candidates.

## Risks

- shader-property virtual `+0x170` may create or mutate pass lists;
- linked pass order can affect state sorting or transparency/alpha behavior;
- per-pass update owner may carry skinning or animation state;
- category byte and output index are not interchangeable;
- caching across frames without complete generation tracking creates stale
  materials or transforms;
- batching must not merge alpha-tested, skinned, or two-sided differences.

## Required measurements

- accepted geometries versus linked passes;
- pass-list virtual calls and total linked nodes;
- repeated geometry/property pairs across cascades and lights;
- time in `0x14281C730`, property virtual `+0x170`, and `0x142813740`;
- worker-versus-merge calls to `0x142813740` and whether the inner update does
  real work on the second call;
- bucket distribution by category/output;
- static opaque, alpha-tested, skinned, and repeated-mesh pass counts;
- exact job/pass order hashes before and after fused expansion.
- ordinary versus bulk prepared ranges;
- geometry-type distribution at `0x1428909C0`;
- draw ranges per bulk packet;
- `BSInstanceGroup` logical instances per instanced draw;
- type-`0x0F` combined passes per combined traversal group;
- final D3D11 `Draw*` call count and arguments.

## Verdicts

| Claim | Verdict |
|---|---|
| Modes `0x10` and `0x11` use one pass-expansion handler | `CONFIRMED` |
| Accepted geometry can expand to a linked list of several passes | `CONFIRMED` |
| Handler writes into 69 output slots per category | `CONFIRMED` |
| Fused output-mask expansion can remove repeated pass-list walks | `DESIGN` |
| Pass lists are immutable across frames | `INCONCLUSIVE` and unsafe to assume |
| One shadow pass always equals one final draw | `DISPUTE` |
| Stock bulk packets eliminate individual draw calls | `DISPUTE`; they sort state but loop draw ranges |
| One `BSInstanceGroup` pass uses one `DrawIndexedInstanced` call | `CONFIRMED` |
| One type-`0x0F` combined pass normally uses one `DrawIndexed`-family call | `CONFIRMED` |
| Final D3D11 draw method identities are known | `CONFIRMED` through immediate-context initialization and COM vtable offsets |

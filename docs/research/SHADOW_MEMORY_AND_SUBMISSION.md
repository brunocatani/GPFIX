# Fallout 4 VR Shadow Memory and Submission Costs

**Status:** static allocation and queue topology recovered; runtime allocation
counts and cache-miss data pending

## Why RAM speed affects this path

The recovered CPU work is dominated by pointer-rich scene traversal, virtual
callbacks, per-object job records, shared atomics, result bitsets, and serial
merges. These operations have low arithmetic intensity. A faster CPU core can
still stall on cache misses and shared cache-line ownership, which explains why
memory latency and RAM speed can affect shadow-heavy scenes.

The no-quality-loss response is to improve data flow:

- walk scene containers fewer times;
- classify several outputs from one loaded object/bound;
- write thread-private contiguous shards;
- merge sequentially;
- remove per-object locks and shared atomic job claims;
- pool recurring task storage;
- submit fewer compatible draws.

## Per-map task allocation

Shadow task helper `0x1428BC4B0` performs this sequence for each submitted map:

1. clone/capture a `0x250`-class render context through `0x142813170`;
2. allocate a `0x4C0` byte task object from the engine heap;
3. initialize it through `0x1428AAA30` with a fixed work count of `1`;
4. start asynchronous preparation through `0x1428AAC40`;
5. allocate and enqueue a `0x20` byte renderer callable;
6. the submission callable at `0x1428CB530` waits/consumes the prepared task,
   destroys it, and returns it to the heap.

The fixed work count of one prevents intra-map generic task partitioning. The
allocate/prepare/queue/free cycle repeats for directional, focus, and local
maps.

## Directional renderer callables

Base queued helper `0x142931C50` enqueues multiple renderer callables around a
directional entry:

- a primary setup/render callable;
- an additional secondary callable when the light virtual at `+0x30` is true;
- a final cleanup/release callable.

The queue stores heap-backed `std::function` objects of approximately `0x20`
bytes in the recovered constructors. The single `RenderSubmissionThread`
drains and destroys them serially.

Small allocations are not assumed to dominate. However, many local maps can
turn them into allocator traffic, cache pollution, and cross-thread ownership
transfers. Runtime allocation counting is required.

## Safe allocation redesign

Use frame-generation-owned pools for shadow preparation records and renderer
callables:

- reserve from measured peak maps/callables;
- allocate contiguous slots with no per-map general-heap call;
- retain engine references explicitly in each slot;
- recycle a generation only after its preparation future and submission
  callable complete;
- flush and rebuild pools on device reset and renderer shutdown;
- fall back to stock allocation when capacity or lifetime proof fails.

This changes allocation, not rendering. It must preserve callable order and
destruction timing.

## Submission boundary

One `RenderSubmissionThread` instance is created at `0x1428BBA10`. Thread
entry `0x1428BB990` drains callables through `0x1428C97F0`; pop/wait helper
`0x1428C9AF0` protects the queue with a mutex and condition variable. Callables
execute one at a time.

The common map renderer at `0x142931940` selects depth target mode `0` and
flushes renderer state before drawing. Target flush `0x141D9B190` converts
that mode into a full depth-plus-stencil clear of the selected DSV slice. The
clear and subsequent draw therefore execute on the same ordered submission
owner for queued maps. The logical clear area can be large even when task
preparation was parallel; the captured focus slice is 8192x8192 D16, or
128 MiB of logical depth area.

Queued directional maps use a distinct two-stage sequence. Setup callable
`0x142932720` clears in-progress primary target `0x10` only at update-interval
start. Callable `0x1429327C0` optionally swaps `0xF` and `0x10`, performs a
complete same-slice copy from completed primary `0xF` to composite `0xE`, and
binds `0xE` before the secondary task. These copy and target-transition calls
also execute serially on the submission owner.

This is compatible with D3D11 immediate-context ownership. It is not evidence
that all shadow preparation is single-threaded, but it is a hard serial draw
submission boundary.

### Serial prepared-packet consumer

Task range dispatcher `0x1428AA8D0` selects ordinary pass execution or a bulk
prepared-packet range. The bulk range is consumed by `0x141D97AA0` on the
ordered renderer owner.

`0x141D97AA0` is already a substantial state-difference engine. For every
packet it compares or updates:

- shader and raster state;
- vertex and index buffers;
- textures and samplers;
- shader-resource bitsets;
- several constant-buffer families;
- dynamic buffer uploads;
- stereo/instancing-dependent draw data.

It then calls a geometry-specific final helper. Generic final helper
`0x141DA51E0` reads a draw-range count at packet `+0x0C` and loops one renderer
draw-method call per range.

This refines the submission bottleneck:

- stock already removes many redundant state bindings;
- it does not merge heterogeneous draw ranges into one driver call;
- all packet state comparisons, uploads, and surviving draw-method calls are
  still consumed serially;
- one pass or prepared packet can produce several final draws.

### Prepared ordering and run construction

There is no second prepared-packet sort. The exact order is inherited from
the accumulator finalizer:

1. `0x14281ED80` reverse-fills the pass-pointer array and sorts it through
   `0x142823C70` by `pass+0x08` ascending, then `pass+0x48` descending. Full
   comparator ties retain their presented order.
2. preparation task `0x1428AACB0` invokes `0x1428AAE20` once per array index;
   each job reads the pass at that index and writes its prepared result to the
   matching output index at task field `+0x420`;
3. only after all preparation work completes, `0x1428AACB0` scans the original
   pass array in index order and emits a boundary whenever either `pass+0x08`
   or `pass+0x48` changes;
4. `0x1428AA8D0` consumes each consecutive run without reordering it. A run
   with no prepared first entry uses ordinary pass execution; a prepared run
   is sent to `0x141D97AA0`.

Thus the prepared run key is exactly the earlier two-field pass sort key. The
parallel preparation stage is order-preserving, not a batching sort. Any
replacement may distribute preparation by stable index, but it must publish
results back to the original indices and retain the presented order of full
ties. A new material or geometry reorder is not stock-equivalent without a
separate proof that every affected pass is opaque and order-independent.

Therefore another state sort by itself is not a major overhaul. Candidate
rejection before packet creation, exact instancing, static packet reuse, and a
smaller final range count are the high-value mechanisms.

D3D initialization at `0x141D9BC60` stores the immediate
`ID3D11DeviceContext` in `0x146235AB0`. The final draw vtable offsets are
`+0x60 DrawIndexed`, `+0x68 Draw`, `+0xA0 DrawIndexedInstanced`, and
`+0xA8 DrawInstanced`. These are exact API boundaries for submission timing and
draw counts.

Do not call the immediate context concurrently. VR has a dormant deferred
context constructor at `0x141D99200`, but the shadow submission thread at
`0x1428BB990` explicitly selects the immediate context and no stock shadow
command-list lifecycle was recovered. See
`SHADOW_D3D11_COMMAND_RECORDING.md`.

The safe performance paths are:

1. remove irrelevant casters before pass creation;
2. fuse repeated traversal and classification;
3. prepare immutable pass records in parallel;
4. batch compatible static geometry and repeated meshes;
5. sort state-compatible passes while preserving required order;
6. enqueue fewer, larger renderer callables;
7. keep final immediate-context calls ordered on one owner.

After these changes, deferred contexts can be benchmarked as a driver-side CPU
recording optimization. They require private renderer state and ordered
command-list execution; they do not make D3D11 shadow maps run concurrently on
the GPU.

## Draw batching constraints

Opaque depth-only shadow draws can be combined only when these contracts match:

- vertex/index buffers or a supported instance representation;
- input layout and vertex shader permutation;
- alpha-test state and texture/material bindings;
- cull/two-sided state;
- skinning/morph/animation state;
- depth bias and light/map constants;
- world transform delivery method;
- shadow map, cascade, viewport, and scissor.

Alpha-tested foliage, skinned actors, and heterogeneous materials cannot be
blindly merged. Static opaque precombined geometry and repeated identical
meshes are the first candidates.

D3D11 indirect drawing does not provide a general heterogeneous multi-draw
stream. `DrawIndexedInstancedIndirect` helps only after compatible geometry is
grouped into a small number of batches.

## Required measurements

- task and callable allocations per frame by shadow family;
- total bytes, peak live objects, allocator time, and allocation thread;
- cache misses and memory bandwidth in scene traversal, job capture, and
  merge;
- render-queue depth, producer wait, consumer idle time, and callable duration;
- DSV target/slice, complete-slice clear count, logical area, and GPU clear
  time by shadow family;
- directional `0xF -> 0xE` copy count, logical bytes, driver time, and GPU time;
- state changes and draw calls per map;
- ordinary versus bulk packet ranges and CPU time in `0x141D97AA0`;
- prepared packets, draw ranges, and state/resource changes per packet;
- final renderer/D3D11 draw-method call counts and arguments;
- compatible batch population by shader/material/geometry key;
- CPU submission time saved per removed draw;
- GPU effect of larger batches and changed ordering.

## Verdicts

| Claim | Verdict |
|---|---|
| Each shadow map uses a fresh `0x4C0` preparation task | `CONFIRMED` |
| Generic preparation receives work count one per map | `CONFIRMED` |
| Renderer callables are consumed by one submission thread | `CONFIRMED` |
| Every common-renderer shadow map requests a complete selected-slice clear | `CONFIRMED` |
| Queued directional composition copies completed primary `0xF` to `0xE` | `CONFIRMED` |
| General-heap traffic is a dominant frame cost | `INCONCLUSIVE`, measure |
| Pooling can remove recurring allocations without quality loss | `DESIGN` |
| Concurrent D3D11 immediate-context submission is safe | `DISPUTE` |
| Stock shadow rendering uses the dormant deferred-context helper | `DISPUTE` |
| Deferred command recording can be added without private renderer state | `DISPUTE` |
| Ordered deferred recording can reduce driver-side CPU cost | `DESIGN`, runtime benchmark required |
| Batching compatible shadow draws can reduce CPU submission | `DESIGN`, census required |
| Stock bulk preparation already suppresses redundant state changes | `CONFIRMED` |
| Stock bulk preparation removes individual draw-range calls | `DISPUTE` |

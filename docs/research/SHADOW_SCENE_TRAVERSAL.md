# Fallout 4 VR Shadow Scene Traversal

**Status:** packed traversal and synchronization boundaries recovered; record
field semantics remain partly unnamed

## Coordinator

Scene collector `0x141D4CF30` performs this sequence synchronously:

1. begin multithreaded accumulation capture through `0x1428755C0` when enabled;
2. increment two renderer protection counters through `0x142890780(1)`;
3. walk packed lane at culling-process `+0x128` through `0x141D4F0E0`;
4. clear renderer TLS pointer `+0x1538`;
5. walk packed lane at `+0xE8` through `0x141D4F0E0`;
6. clear TLS again;
7. walk a third paged range sourced from `+0x70/+0x80/+0x90/+0x98`
   through `0x141D4F490`;
8. clear TLS, decrement the protection counters, dispatch accumulation workers,
   wait, and merge through `0x142875600`.

The three lanes are processed one after another. Accepted-object work can run
on four participants only after serial job capture.

## Upstream Umbra query is already multi-cascade

Function `0x142842E60` prepares the shadow visibility query before directional
collection:

1. read the directional cascade count from light object `+0x190`;
2. resize a global culling-context array through `0x142864AB0`;
3. use a `0x180` byte context stride;
4. for every cascade selected by mask `0x146885CC4`, copy its entry camera into
   the corresponding context and mark the context active;
5. place the full selected mask, directional-light owner, distance, scene
   arrays, and query flags into one parameter block;
6. call `BSPrecomputedVisibility::MultiCellVisibilityData::DoQuery` at
   `0x14277D010` once.

The engine therefore already shares the expensive Umbra/tome query across
selected cascades. The later waste is materialization and consumption:

- results are represented through per-cascade `0x180` culling contexts;
- `0x14290D640` selects each context by cascade index;
- `0x141D4CF30` walks its three packed lanes;
- pass expansion repeats for objects present in several cascades.

The best fusion boundary is to retain an object-to-cascade output mask from
the shared query, rather than flattening the same object into several lists and
recovering the union later. This requires extending result materialization,
not replacing Umbra.

### Exact split materializer

The object-to-cascade mask already exists.

Result processor `0x14277EFD0` maps a returned Umbra object ID and calls
`0x1427E05F0` with the object ID, query metadata, global per-cascade culling
array, and full selected cascade mask from query parameter offset `+0x1C`.

When split materialization is active, `0x1427E05F0` resolves the object, walks
its bound/node records, and calls `0x1427E1ED0`. That function constructs an
AABB and calls `0x1428E9C30`, which returns a bitmask identifying the active
split/cascade volumes intersected by the object bound.

`0x1427E1ED0` passes the object record, intersection mask, and selected mask to
`0x1427E0760`. The latter walks the selected mask, checks the corresponding
intersection bit, and appends the object into every relevant `0x180` cascade
context through `0x141D4F840`.

Stock therefore evaluates a multi-cascade AABB mask once per object. The
overhaul must reuse this mask. Adding another equivalent per-cascade AABB test
after packed materialization would duplicate work.

### Per-object-per-cascade materialization lock

`0x1427E0760` protects every cascade context with its own owner-thread,
reentrant spinlock at context offsets `+0x0/+0x4`. For every relevant
object-cascade pair it calls `GetCurrentThreadId`, attempts an atomic lock,
spins and can call `Sleep`, appends through `0x141D4F840`, then releases the
lock.

This is separate from the shared result-bitset lock in `0x14277EFD0`. One
Umbra result can pay one global dedup lock plus several cascade materialization
locks.

### Exact `0x180` context ownership and packed writer

The `0x180` object is not a flat append vector. Constructor
`0x142863E00` initializes four independent paged-container owners inside each
context. The context begins with the reentrant lock at `+0x0/+0x4`; the paged
owners begin at `+0x70`, `+0xA8`, `+0xE8`, and `+0x128`.

Appender `0x141D4F840` routes an object into one of the large packed lanes at
`+0xA8` or `+0x128`, or into the smaller paged lane at `+0x70`, according to
the object's virtual query and materialization flags. Large packed pages hold
at most `0x200` records and are `0x3A70` bytes. The writer copies context state
into each new page, stores:

- the object pointer at page `+0x2060 + index*8`;
- four bound floats in structure-of-arrays form;
- five classification bytes per record near page `+0x3060`;
- the record count at page `+0x3A68`.

The low-level writer `0x141D52020` increments the packed record count and
clears three transient context flags after every append. This proves that a
safe merge cannot copy only object pointers or concatenate arbitrary records.
The bounds, all five classification bytes, page flags, and group continuity
must remain aligned.

Reset `0x141D4D0C0` clears the lane owners and current-page pointers. Array
resize helper `0x142864AB0` constructs and destroys complete `0x180` contexts.
There is no recovered stock merge operation for these contexts.

Visibility merge `0x1428E4450` is not such an operation. It merges a different
aligned visibility structure with a `0x4000` payload and is called by
`0x142786670` for visibility-worker state. It must not be reused for cascade
collector contexts.

### Safe lock-removal designs

Two designs are currently supported by the recovered contracts.

1. **Ordered lightweight result shards.** Each visibility worker records the
   resolved object, four bound floats, materialization flags, cascade mask,
   and original result ordinal in private contiguous storage. After the query
   barrier, one ordered materializer calls the stock `0x141D4F840` writer.
   This removes both hot locks and preserves byte-for-byte packed ordering,
   but the final append is serial.
2. **Independent packed contexts with segmented consumption.** Each worker
   owns a complete context per cascade and appends without locks. Downstream
   traversal consumes the worker contexts in stable result-range order instead
   of physically merging partial pages. This can parallelize materialization,
   but grouped runs that cross a worker boundary require an explicit decoded
   continuation contract. It must not splice partially filled `0x3A70` pages.

The first design is the minimum-risk implementation. The second is the
scalable design only after runtime capture proves result-range ordering and
group boundary behavior. A raw page-chain splice is rejected because a
worker's last page can be partial and group state can continue into the next
logical range.

The scalable replacement is private per-worker/per-cascade append shards and
one ordered merge. The larger fused representation stores the object plus its
cascade mask once and defers per-cascade pass output to the fused classifier.

Split-materialization control byte RVA `0x391D848` is initialized to `1` in
the current executable. The lock-heavy object-to-cascade expansion is
therefore not merely dormant code in the inspected image.

## Packed page layout

Both inner functions have nearly identical loops. A main page advances by
`0x74E` qwords, or `0x3A70` bytes. Recovered fields include:

- record count at qword `0x74D`, byte offset `0x3A68`;
- object-pointer array beginning at qword `0x40C`, byte offset `0x2060`;
- five classification bytes per record beginning near byte offset `0x3060`;
- a next-page link adjacent to the page end;
- page/range begin and end cursors in the surrounding container.

The loops load one object pointer and its packed flags, run special-type and
visibility conditions, and call accumulator virtual `+0x160` for accepted
objects or object groups.

## Grouped runs cross page boundaries

The loop carries three values across records and page transitions:

- current group object pointer;
- current index within that object's run;
- whether the group is waiting for a flag transition.

It reads a run length from the grouped object and can advance the logical run
across the end of a packed page. It invokes the accumulator callback once for
the group only when the packed classification bytes establish the required
transition.

Therefore these records are not independent work items. Splitting at an
arbitrary page or record can duplicate or omit grouped callbacks.

Safe partition boundaries must be one of:

- the three top-level lanes;
- a page boundary whose incoming group state is proved empty;
- pre-scanned chunks that carry explicit group continuation state;
- immutable decoded groups generated by one serial prepass.

## Per-record runtime-mode call

Both inner loops call `0x1427E0D50` for each record. The function only tests
three global bytes and returns true when:

```text
0x146878AD0 != 0
and 0x14391D830 != 0
and 0x146878AD1 == 0
```

Writer recovery now bounds the mutable state:

- `0x146878AD0` is written by setter `0x1427E0D90`, called from
  `0x14277B600` and `0x140517900`;
- `0x146878AD1` is written by `0x1427E0DE0`, including explicit brackets in
  directional collector `0x14290D640`;
- `0x14391D830` has no recovered runtime writer and behaves as a settings
  byte.

`0x1427E0D90` is reached only from renderer startup `0x14277B600` and console
toggle `0x140517900`. `0x1427E0DE0` is reached from directional collection
`0x14290D640` and area update `0x140F07720`. No setter is reachable from either
packed inner loop or its accumulator callback path. The bytes are ordinary
non-atomic storage, which shows that stock assumes serialized writer
ownership rather than a supported concurrent transition.

Within the directional path, `AD1` is set before collection and restored only
after all selected cascade calls complete. `0x1427E0D50` is therefore
constantly false throughout those packed walks. Local/focus walks use the
state established before collector entry.

`0x142890780` does not protect these bytes. It changes reference counters at
two unrelated renderer objects, and its only callers are the beginning and
end of `0x141D4CF30`. The earlier suggestion that it protected the mode is
withdrawn.

It is safe in the recovered stock call graph to evaluate `0x1427E0D50` once
at `0x141D4CF30` entry and pass the captured boolean to all three lane walks.
Hot changes must be committed only at a clean collector/frame-generation
boundary. GPFIX must not introduce an unsynchronized writer that stock does
not support.

## Natural parallel design

### Stage 1: snapshot lane ranges

Capture the three range owners, page links, record counts, packed flags, and
required renderer mode under the same protection lifetime as stock.

The stronger implementation captures the shared `DoQuery` object result and
its cascade mask before separate packed lists are consumed. A compatibility
fallback can union the existing per-cascade lists and preserve first-occurrence
order, but that retains more memory traffic.

### Stage 2: decode stable work chunks

Either:

- assign one worker to each top-level lane; or
- perform a lightweight ordered prepass that emits complete grouped ranges and
  safe independent record ranges.

### Stage 3: fused output classification

For each decoded object/group, evaluate every selected cascade, temporal
partition, and eligible local-light output against the already loaded object
state. Write only to thread-private contiguous shards.

### Stage 4: ordered merge and stock pass creation

Merge by lane, page, record, group, light, cascade, and partition order. Feed
the existing accumulator handlers under their required TLS state. Do not call
the stock mutable accumulator concurrently from lane workers.

## Memory improvements

- one object-pointer load can serve all selected cascades;
- packed flags are read once instead of once per map;
- decoded groups can be stored contiguously;
- private shards avoid shared cache-line ownership;
- sequential ordered merge replaces pointer-heavy repeated traversal;
- block/light-space rejection can skip complete decoded groups before pass
  creation.

## Required measurements

- pages and records in each of the three lanes;
- group count, average/max run length, and cross-page groups;
- time in `0x141D4F0E0` and `0x141D4F490` separately;
- accumulator callbacks versus records visited;
- cache misses, branch misses, and bytes read;
- captured `0x1427E0D50` value per collector call and any attempted writer
  transition while a collector generation is active;
- TLS `+0x1538` changes and special-node callbacks;
- exact identity/order sequence per lane.

## Verdicts

| Claim | Verdict |
|---|---|
| Shadow collector walks three top-level lanes serially | `CONFIRMED` |
| Main packed pages advance by `0x3A70` bytes | `CONFIRMED` two functions |
| Each record carries object pointer plus five packed classification bytes | `CONFIRMED` |
| Group state can cross page boundaries | `CONFIRMED` |
| Arbitrary record/page parallelization is safe | `DISPUTE` |
| Three-lane or group-aware parallelization can preserve order | `DESIGN` |
| Per-record mode call can be hoisted to collector entry | `CONFIRMED` for the recovered stock call graph |
| `0x142890780` protects the pre-culling mode bytes | `DISPUTE` |

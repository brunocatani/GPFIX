# Fallout 4 VR Directional-Shadow Temporal Partitioning

**Status:** static binary behavior recovered; runtime counters remain required

## Corrected model

The two FO4VR directional-entry cameras and accumulators are not proved to be
independent left-eye and right-eye shadow maps. The recovered control flow
instead proves a temporal two-stage classification and rendering scheme that
does not exist in the same form in flat Fallout 4.

Each FO4VR directional entry has a `0x110` byte stride and contains:

- primary camera `+0x40`;
- secondary camera `+0x48`;
- primary accumulator `+0x50`;
- secondary accumulator `+0x58`;
- resource identifiers `+0x60`, `+0x64`, and `+0x68`;
- cascade/resource index `+0x6C`;
- culling process `+0xF8`.

Flat Fallout 4 uses a `0xF0` byte entry. Its recovered directional setup uses
one camera at `+0x40` and one accumulator at `+0x48`. This is direct evidence
that the extra FO4VR camera/accumulator pair is a VR addition, but it does not
by itself establish an eye assignment.

## Frame scheduler

The directional coordinator `0x142846D60` computes two state bytes from the
current frame counter `0x1465A2B48` and the next scheduled update frame at
`0x146885CCC`:

1. `0x14392D0A0` becomes true when the current frame reaches the scheduled
   update frame.
2. When an update is due, `0x14290D5C0` runs and the next update is set to the
   current frame plus `max(1, 0x14391FE08)`.
3. `0x14689BA38` becomes true on the frame immediately before the next update.
4. On that pre-update frame, `0x14290F740` deep-copies primary camera `+0x40`
   into secondary camera `+0x48` for every cascade and copies the remaining
   projection/frustum fields.
5. Resource setup `0x1429327C0` swaps entry resource IDs `+0x64` and `+0x68`
   when `0x14689BA38` is true.

## Exact three-resource depth contract

The queued directional renderer at `0x142931C50` and its callable bodies now
establish the three resource roles:

| Entry field | ID at construction | Role |
|---:|---:|---|
| `+0x60` | `0xE` | per-frame composite destination consumed after both partitions |
| `+0x64` | `0xF` | completed primary temporal map/source |
| `+0x68` | `0x10` | alternate in-progress primary temporal map |
| `+0x6C` | cascade index | array subresource for all three targets |

First setup callable `0x142932720` selects `+0x68` for directional lights.
When `0x14392D0A0` marks the start of a scheduled update interval, it binds the
selected slice with depth-clear mode `1`; renderer flush therefore clears the
complete in-progress depth slice. On later frames in the same interval, it
binds the same target with mode `3` and does not clear it, allowing the primary
partition to be completed incrementally.

At the pre-update/rotation boundary, `0x14689BA38` becomes true. Callable
`0x1429327C0` swaps `+0x64` and `+0x68`, making the completed in-progress map
the new `+0x64` source and the old completed map the next `+0x68` work target.

`0x1429327C0` then calls `0x141DBAC50` with:

```text
source target = entry +0x64
source slice  = entry +0x6C
dest target   = entry +0x60
dest slice    = entry +0x6C
```

`0x141DBAC50` resolves the two depth resources and reaches device virtual
method `+0x170` through `0x141DBCE80`. Its arguments match
`CopySubresourceRegion`: the complete completed-primary slice is copied from
`0xF` to composite target `0xE`. The callable then binds `0xE` with mode `3`,
and the secondary/current partition renders on top of that copied depth.

This copy occurs in the queued directional two-partition path for every
rendered directional entry. The resource swap occurs only at the rotation
boundary. IDs `0xF` and `0x10` are therefore not duplicate eye maps and are not
three redundant complete shadow draws.

For D16 resolution `R`, one complete copy has logical source-plus-destination
traffic of:

```text
2 resources * R * R * 2 bytes = 4 * R^2 bytes
```

That is 16 MiB at 2048 and 256 MiB at 8192 per copied cascade slice before
compression or driver-specific copy behavior. These are logical byte counts,
not measured DRAM traffic.

The local executable contains the setting string
`iShadowUpdateFrameDelay:VR`. The value at `0x14391FE08` is therefore a strong
candidate for that setting's live value, but the registration pointer has not
yet been recovered. This association remains `PARTIAL`; the frame-delay
behavior itself is `CONFIRMED`.

Direct PE-data inspection of the current unrelocated executable confirms these
compiled values:

- update-frame delay RVA `0x391FE08`: `3`;
- directional split-count global RVA `0x3924818`: `4`;
- shadow resolution RVA `0x39266F0`: `2048`.

The split-count global being four does not make retail VR a complete
four-cascade implementation. Directional setup at RVA `0x290DC09` contains a
hard-coded comparison against two, and the shader/allocation path contains
additional two-entry assumptions. The local Community Shaders extension
patches these consumers to four.

## Two-stage accumulator classifier

The scheduled-update call to directional collection `0x14290D640` uses mode
`2`. A non-update call uses mode `3`.

In the visibility-query branch:

- mode `3` skips the primary accumulator traversal;
- mode `2` traverses the primary accumulator and then the secondary;
- the secondary accumulator is always traversed;
- the secondary accumulator is constructed with mode `1`.

Accumulator callback `BSShaderAccumulator::vfunction45` at `0x14281BD40`
implements the modes:

- mode `0`: normal pass construction;
- mode `1`: normal pass construction only when shader-property flag bit 53 is
  clear;
- mode `2`: compare geometry matrices/bounds through `0x141C0F240`; set or
  clear bit 53, retain selected geometry in the list at accumulator `+0xF6C0`,
  and do not perform normal pass construction in this callback;
- other nonzero modes, including mode `3`, return without normal pass
  construction.

Local CommonLibF4 names shader-property bit 53 `kAnisotropicLighting`. The
engine temporarily uses the same bit as a routing marker in this shadow path.
That name must not be used as the semantic description of the transient
shadow state.

Primary finalizer `0x14281BF40` later processes the retained `+0xF6C0` list in
chunks controlled by `max(1, 0x14391FE08)`. It calls the normal accumulator
handler for each retained geometry. The secondary path handles geometry whose
transient routing bit remains clear. The two accumulators therefore partition
work; they are not interchangeable duplicate lists.

## Consequence for the Community Shaders pointer patch

The local Community Shaders reference patches the two secondary collection
displacements from `+0x58` to `+0x50` and describes this as sharing shadow
maps. Static analysis does not prove a 50% reduction:

- both scene-traversal call sites remain;
- the primary and secondary accumulators have different mode contracts;
- mode `2` records deferred geometry instead of building the normal pass;
- the primary retained list is finalized separately;
- aliasing the pointers can change partition membership or insert the same
  retained geometry more than once.

The patch may still change runtime cost or visual behavior, but its claimed
mechanism is `DISPUTE` until draw, caster, and resource captures prove it.

## Safe optimization direction

The correct target is a single traversal that reproduces the two-stage
partition explicitly:

1. Snapshot each selected cascade's cameras, culling state, and update mode.
2. Traverse each scene block once.
3. Apply the exact stock mode-2 matrix/bounds predicate when an update is due.
4. Append each geometry to a stable primary-deferred or secondary-normal
   thread-local list without mutating the shared shader-property flag.
5. Merge by original block and object order.
6. Feed the stock primary and secondary accumulator handlers with the exact
   lists expected by their existing render tasks.
7. Preserve camera copy, resource swap, update-frame cadence, and finalizer
   ordering.

The fused implementation must also preserve the exact primary build and
composite contract. It may remove the full-slice copy only through a separately
validated representation, such as exact dual-map comparison or a complete
generation-aware composite reuse path. Aliasing `0xE`, `0xF`, and `0x10` would
destroy either the completed primary history or the in-progress build.

Avoiding the transient shared flag removes a data race from any future
parallel implementation. It also avoids modifying material state that other
renderer work can observe.

## Directional traversal-count bound

Let:

- `S` be the number of selected cascades;
- `D = max(1, iShadowUpdateFrameDelay)`;
- one update frame run the primary classifier plus the secondary builder;
- each other frame run only the secondary builder.

Over `D` frames, the current outer traversal count is:

```text
stock scene walks = S * (D + 1)
average per frame = S * (D + 1) / D
```

Fusing only the two partitions on the update frame changes this to `S * D`
walks over the interval, a container-walk reduction of `1 / (D + 1)`. At
`D = 3`, that is 25% fewer directional outer walks, not 50%.

Fusing all selected cascades into one scene-container walk per frame changes
the interval total to `D` walks. With `S = 3` and `D = 3`, the outer-walk count
falls from 12 to 3 over the interval, or 75%. Every cascade predicate still
runs for relevant objects, so this is not a 75% reduction in complete shadow
CPU time. It removes repeated pointer traversal, object fetch, type checks,
and virtual dispatch.

The formula is an architectural bound, not a measured FPS estimate.

## Cascade-selection rotation

Frame function `0x14284E9E0` writes selected cascade mask `0x146885CC4` before
the shadow coordinator runs.

Its normal long-distance pattern is indexed by frame number modulo four:

| Frame modulo 4 | Mask | Selected cascades |
|---:|---:|---|
| 0 | `0x3` | 0 and 1 |
| 1 | `0x5` | 0 and 2 |
| 2 | `0x3` | 0 and 1 |
| 3 | `0x9` | 0 and 3 |

Coordinator `0x142846D60` writes the reference frame at `0x146885CC8` during
the same long-distance path. Thus the modulo-four table is the normal active
selection in that path, not only a one-time startup pattern.

Other conditions select:

- `0x3` when configured directional distance is not larger than the compared
  camera distance field;
- `0xF` outside the ten-frame reference window or as the initial fallback.

With four valid cascades, the rotating table updates two cascades per frame:
cascade 0 every frame, cascade 1 every second frame, and cascades 2 and 3 every
fourth frame. Stock FO4VR normally allocates only two cascades, so the dormant
bits and compiled count global do not establish that retail VR displayed four
working cascades. They show an incomplete four-cascade design disabled by
hard-coded two-entry consumers.

The local Community Shaders four-cascade extension patches all four mask sites
to `0xF` and reports that all four cascades render every frame. This changes
the intended rotating four-cascade update count from two maps per frame to
four. It improves temporal freshness but doubles cascade update count before
caster/draw complexity is considered.

Preserving the full-every-frame quality baseline requires traversal fusion and
parallel preparation, not silently restoring the rotating schedule. The
rotation can remain an explicit performance mode only with user approval of
the far-cascade temporal update tradeoff. Exact map reuse is quality-neutral
only when every map input is unchanged.

## Required runtime proof

- per-cascade update-due and pre-update frame markers;
- primary-deferred and secondary-normal geometry counts;
- stable identity/order hashes for both lists;
- number of repeated geometry visits across both traversals;
- draw/pass counts emitted by both accumulators;
- resource IDs and depth targets bound by each queued task;
- complete-slice `0xF -> 0xE` copy count, resolution, bytes, and GPU time;
- interval-start clear count for in-progress target `0x10`;
- percentage of frames that skip the primary traversal;
- CPU time for classifier traversal, secondary traversal, primary finalizer,
  and final submission;
- bit-identical list comparison between stock and a future fused classifier.

## Verdicts

| Claim | Verdict |
|---|---|
| FO4VR has two directional cameras and accumulators per cascade | `CONFIRMED` |
| The pair is a simple left/right-eye duplicate | `DISPUTE` |
| The primary mode-2 path classifies and defers geometry | `CONFIRMED` |
| The secondary mode-1 path excludes the transiently marked geometry | `CONFIRMED` |
| Directional updates use a multi-frame schedule and pre-update copy/swap | `CONFIRMED` |
| `0xF` is completed primary, `0x10` is in-progress primary, and `0xE` is composite | `CONFIRMED` |
| Queued directional composition copies completed primary `0xF` to `0xE` before secondary rendering | `CONFIRMED` |
| The three resources are redundant left/right-eye maps | `DISPUTE` |
| The local two-byte pointer patch halves directional shadow work | `DISPUTE` |
| One fused traversal can preserve the stock partition | `DESIGN`, runtime equivalence required |

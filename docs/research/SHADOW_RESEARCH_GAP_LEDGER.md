# FO4VR Shadow Research Gap Ledger

**Status:** active evidence backlog

## Purpose

This file separates questions that can still be answered through static
reverse engineering from questions that require runtime measurement. It
prevents an unmeasured hypothesis from being promoted into an implementation
decision.

## Static reverse-engineering backlog

| Priority | Question | Current evidence | Required proof |
|---:|---|---|---|
| 1 | Can accepted-job workers bypass the serial lane-0 replay safely? | closed static design: stock already performs pass generation concurrently under TLS capture; `0x141DABC60` locks pass-state refresh; stable job chunks can own exclusive lanes; special second-stream replay remains coordinator-ordered | runtime identity/order capture plus active-lane finalizer implementation proof |
| 2 | May prepared shadow packets be reordered beyond the accumulator sort? | closed: preparation is index-parallel and order-preserving; run boundaries use the same `pass+0x08` and `pass+0x48` fields as the prior comparator | retain stock two-field order and stable full ties; treat any new material/geometry reorder as a separate equivalence experiment |
| 3 | Can the captured packed traversal mode remain valid with third-party runtime changes? | stock writers and collector lifetime are recovered; no writer is reachable during a packed walk | enforce GPFIX changes at collector/frame boundaries and record unexpected generation changes |
| 4 | How are final focus/local target-7 slices assigned and retired? | target 6 is one-slice scratch; copy shader publishes to target 7 using parameter `+0x88`; entry `+0x6C` is not sufficient for focus ownership | recover copy-parameter producer, family reachability, publication generation, and reset ownership |
| 5 | Which engine mutations can provide static-caster generations? | property pass-cache clear, static-collection resource lifetime, cell lifecycle, and per-reference attach/detach are recovered | recover attached-reference transform, destructible, settlement, and render-origin owners; unknown families fail open |
| 6 | Can static and dynamic local depth be combined without changing stock filtering? | closed architecture rule: precompose depth per texel before stock PCF, or reconstruct the comparison per tap; `min` of two completed PCF factors is not equivalent | runtime resource/viewport capture selects region depth publication versus exact dual-map consumer |
| 7 | Which shadow task producer owns every clear/copy callable? | common and directional paths are mapped; all recovered range and direct imagespace dispatchers exclude legacy effect `0x4F` | instrument VR copy method `0x1427DA730`; if its hit count stays zero across the scene matrix, classify target-6-to-7 publication as dormant |
| 8 | What is portable to flat Fallout 4? | shared families and several fixed-width constraints are confirmed; layouts differ | maintain separate flat addresses/layouts for each adopted VR design |

## Runtime-profiler backlog

| Priority | Measurement | Decision enabled |
|---:|---|---|
| 1 | CPU time by query, materialization, traversal, accumulation, merge, preparation, and submission | select the first implementation target and calculate the serial fraction |
| 2 | Accepted casters, passes, packets, draw ranges, and final D3D draws per map | quantify draw-call overhead and exact batching opportunity |
| 3 | Dynamic-scan count, worker utilization, overlap, and join wait | choose pool width and chunk size |
| 4 | Directional, focus, frustum, and parabolic GPU timestamps | distinguish CPU feed limits from raster, clear, copy, and filter limits |
| 5 | Target, slice, viewport, clear, copy, and resource generations | validate map reuse and regional work |
| 6 | Consecutive-frame light, matrix, atlas, static-caster, and dynamic-caster equality | quantify safe local-map and packet-cache hit rates |
| 7 | Duplicate-ground identities, bounds, depths, draw calls, and depth wins | prove or reject the alleged second-ground shadow waste |
| 8 | Shadow-scoped HS/DS identity and primitive statistics | prove whether tessellation affects stock shadow maps |
| 9 | Filter feature bit, DXBC identity, comparison taps, and per-filter GPU time | preserve or improve filtering without blind quality changes |
| 10 | `D3D11_FEATURE_THREADING`, record/finish/execute time, and driver threads | accept or reject deferred command recording |
| 11 | Cache misses, memory bandwidth, allocation traffic, and atomic contention | select data-layout, pooling, and scheduler work |
| 12 | Controlled shadow-distance slopes with all other state fixed | identify which stage causes Boston distance sensitivity |

## Implementation authorization boundary

The user authorized the pass-through Phase 0 profiler. The first aggregate
instrument was implemented and auto-deployed on 2026-08-25. This authorization
does not extend to culling, scheduler, cache, batching, shadow shader, or
command-list behavior changes. Those remain evidence-dependent decisions.

## Completion criteria for the research phase

Static research is complete only when every high-priority static item is
either recovered or explicitly classified as runtime-only. The performance
overhaul cannot be ranked confidently until runtime priorities 1 through 5
are measured with profiler overhead reported separately.

## Closed static items

- Dynamic shadow-worker partitioning: lane `0` is coordinator work; lanes
  `1..3` are the three workers.
- Dynamic lane merge: `0x14281ED80` reverse-fills one pointer array and invokes
  `0x142823C70`.
- Shadow lane comparator: pass `+0x08` ascending, then pass `+0x48` descending;
  fully equal keys retain presented order.
- Capacity versus stock width: 69 columns are reserved per category, but
  finalizer, merge, and cleanup consume only four.
- Packed traversal-mode ownership: `0x1427E0D90` and `0x1427E0DE0` are the
  only recovered mutable-byte setters; directional collection brackets every
  cascade; one collector-entry snapshot is stock-equivalent.
- Shadow-array publication: target ID `6` is the one-slice source; copy shader
  `0x1427DA730` publishes into target ID `7` using destination slice at
  parameter `+0x88`.
- Legacy copy static reachability: normal VR imagespace ranges stop at effect
  `0x16`, and every recovered direct single-effect call excludes effect
  `0x4F`. The class is constructed, but live execution is now a runtime-only
  question.
- Prepared packet ordering: `0x1428AACB0` prepares by stable array index and
  creates consecutive runs on the same two fields used by the earlier pass
  comparator. `0x1428AA8D0` submits those runs without another sort.
- Accepted-job first-stream replay: stock concurrent generation is retained;
  pass-state refresh is locked at `+0x58`; workers may replay into exclusive
  lanes while the coordinator alone replays the special second stream in
  stable job order.
- Static/dynamic filtering: combine depth before filtering. The first safe
  prototype publishes cached static depth into the active region and draws
  dynamic casters over it, leaving the stock shadow consumer unchanged.
- Shadow tessellation static limit: all recovered HS permutations reject
  technique bit `0x200`, but the shadow generator sets that bit only for some
  pass subfamilies. Active HS/DS use remains a runtime census item.
- Shadow instancing: FO4VR's stock `BSInstanceGroup` supports 150 live
  96-byte records and existing instanced shadow permutations. Reuse must be
  output-local because the global builder changes ordinary scene ownership.

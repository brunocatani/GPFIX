# Fallout 4 VR Shadow Distance Scaling

**Status:** static mechanism confirmed; runtime cost curve pending  
**Primary binary:** Fallout 4 VR 1.2.72 local Ghidra image

## Purpose

This document explains why reducing shadow distance can improve performance.
It separates the directional cascade blend distance from the outer shadow
query distance and identifies the CPU stages affected by each value.

## Two different distance controls

The executable contains both setting names:

- `fDirShadowDistance:Display` at `0x1430B9890`;
- `fShadowDistance:Display` at `0x1430BA060`.

It also contains `fBlendSplitDirShadow:Display`. The verified writable global
at `0x143924808` is the directional close/far cascade boundary used by the
producer and mask scheduler. Local Community Shaders source already treats this
RVA as the cascade/blend distance and resolves
`fBlendSplitDirShadow:Display` for its quality override.

The renderer settings object returned by `0x1427AEEB0` stores a distance at
`+0x100`. The static call graph proves how this cached value is consumed, but
the exact one-to-one setting-name registration for this field is not yet
recovered. Runtime setting/cached-field capture must distinguish
`fShadowDistance` from `fDirShadowDistance` when they have different values.

The active MO2 `Test` profile currently gives both settings the same value,
`3000`, so that configuration cannot distinguish their ownership by value.
It sets `fBlendSplitDirShadow=2000`.

## Directional cascade update mask

Function `0x14284E9E0` writes the selected directional cascade mask at
`0x146885CC4`.

Its recovered policy is:

```text
if cached distance at renderer settings +0x100 <= cascade blend distance:
    selected mask = 0x3
else:
    selected mask follows 0x3, 0x5, 0x3, 0x9 by frame phase
    with a guarded 0xF fallback
```

The normal long-distance sequence always selects near cascade 0 plus one
rotating farther cascade. Its normal popcount remains two. The performance
change at this threshold is not primarily "two maps become four maps every
frame." Instead, the engine starts updating different far outputs over time
and expands the outer query/cascade geometry to the larger configured range.

Coordinator `0x142846D60` consumes the mask, collects the selected directional
entries, queues their render work, and records the frame phase when the cached
distance is larger than the blend boundary.

## Precomputed visibility query distance

Shadow query setup `0x142842E60` computes a single distance for the shared
multi-cascade Umbra/precomputed query:

```text
queryDistance = min(
    scene/camera distance source at owner +0x200 -> +0x14,
    renderer settings cache +0x100,
    engine hard maximum at 0x142C8E708)
```

It then:

1. reads the directional entry/cascade count from light `+0x190`;
2. creates one `0x180` culling context per entry;
3. copies the camera of every cascade selected by mask `0x146885CC4`;
4. stores the full selected mask and computed `queryDistance` in one query
   parameter block;
5. calls `MultiCellVisibilityData::DoQuery` at `0x14277D010` once.

This is the direct CPU mechanism behind shadow-distance sensitivity. A larger
cached distance can enlarge the shared visibility query, return more object
IDs, and increase all later work even though the query itself is shared across
cascades.

## Cascade split distances

Directional producer `0x14290DBD0` constructs per-entry split distances.

Recovered behavior:

- it reads cascade count at global `0x143924818`;
- for a two-entry configuration, it uses writable boundary
  `0x143924808` as the maximum split distance;
- for the extended configuration, it starts from an executable constant;
- it clamps the available scene/camera range by renderer settings `+0x100` and
  by the selected configuration maximum;
- split 0 uses the near value;
- split 1 uses `0x143924808`;
- the last split uses the clamped outer distance;
- intermediate splits use an exponential distribution between the blend
  distance and outer distance.

For an intermediate index `i` and `N` entries, the recovered form is:

```text
split[i] = blendDistance *
           pow(outerDistance / blendDistance,
               (i - 1) / (N - 2))
```

This confirms that the outer distance changes cascade geometry and not only a
late pixel-shader fade.

## Cost propagation

An additional object returned because of a larger query/cascade range can add
cost at every stage:

1. five-worker precomputed visibility result processing;
2. shared result-bitset synchronization;
3. one object-to-cascade AABB mask;
4. one lock and packed append for every selected intersecting cascade;
5. serial packed-lane traversal and job capture;
6. four-way material/pass generation;
7. serial accumulator merge;
8. pass sorting/preparation;
9. one or more ordered D3D11 shadow draws;
10. GPU vertex, alpha-test, and depth raster work.

Distance therefore affects CPU and GPU cost through candidate and accepted
caster counts. Resolution affects a different axis: pixels, clears, copies,
bandwidth, and filter cost. A distance A/B must not also change resolution.

## Why dense Boston is a worst case

The binary does not contain a "Boston" special case. Dense exterior cost can
rise because a larger query volume contains more:

- static/precombined geometry records;
- overlapping cascade memberships;
- alpha-tested foliage and clutter passes;
- shadowed local lights and their separate collections;
- distinct material/pass state changes;
- objects that survive conservative Umbra visibility but lose shadow depth.

The fixed five-worker query, per-result and per-cascade locks, serial packed
traversal, serial merge, and one submission consumer make this density scale
poorly on a modern high-core CPU.

The final attribution remains a runtime measurement. The architecture supports
the observed sensitivity, but it does not prove which stage owns the largest
Boston frame-time share.

## Required runtime distance sweep

The Phase 0 profiler must resolve all three settings and the cached values once
per test run. Use deliberately different values to establish ownership.

For each controlled distance, record:

- selected mask and frame phase;
- query distance passed to `0x14277D010`;
- query candidates and returned object IDs;
- object-to-cascade mask population;
- packed object-cascade append count;
- objects visited, jobs captured, passes generated, and draws submitted;
- CPU time in query, materialization, traversal, accumulation, merge, task
  preparation, and submission;
- asynchronous GPU time and triangle/draw counts per shadow family.

Use the same camera pose, time, weather, cell state, resolution, cascade count,
filter, and focus/local-light state. Capture several complete four-frame mask
cycles after warm-up.

## Optimization consequence

Reducing distance is a valid diagnostic and a performance/quality tradeoff. It
is not the intended overhaul.

The no-quality-loss overhaul must reduce the slope of work per unit distance:

- keep one shared visibility query;
- remove its hot dedup and cascade-materialization locks;
- preserve one object-to-cascade mask instead of duplicating objects early;
- fuse repeated selected-cascade traversal;
- add conservative block and light-space depth rejection;
- batch or instance compatible surviving opaque casters;
- preserve ordered submission and all visible shadow coverage.

## Verdicts

| Claim | Verdict |
|---|---|
| Shadow distance is only a pixel-shader fade | `DISPUTE` |
| Distance changes the directional visibility-query range | `CONFIRMED` |
| Distance changes cascade split geometry | `CONFIRMED` |
| A larger distance can increase caster classification, pass, draw, and GPU depth work | `CONFIRMED` mechanism |
| Long distance always updates all four cascades every frame | `DISPUTE` for the recovered normal scheduler |
| Lowering distance can improve performance | `CONFIRMED` as an architectural mechanism; magnitude pending runtime measurement |
| The largest Boston cost is already proven to be one specific stage | `INCONCLUSIVE` |

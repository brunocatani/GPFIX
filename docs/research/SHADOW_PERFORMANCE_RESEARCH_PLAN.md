# Fallout 4 VR Shadow Performance Overhaul — Research Plan

**Date started:** 2026-08-25  
**Primary authority:** local `Fallout4VR.exe` through `ghidra_fo4vr`  
**Comparison authority:** local flat `Fallout4.exe` through
`ghidra_fo4_flat`  
**Reference source:** local FO4 Community Shaders port, GPFIX capture source,
CommonLibF4VR identifiers, and existing local research  
**External web:** prohibited for this research unless separately approved  
**Output:** evidence, verdicts, call graphs, costs, and overhaul designs in
the GPFIX `docs/research` directory; Markdown remains uncommitted unless the
user explicitly orders a documentation commit

## Goal

Find every technically credible way to improve Fallout 4 VR shadow
performance while preserving or improving shadow quality. FO4VR is the
primary target. Flat Fallout 4 is used to identify shared architecture,
removed optimizations, and version differences.

The central claim under audit is:

> Fallout 4 renders every shadow on one CPU core, which makes dense areas such
> as downtown Boston CPU-bound; reducing shadow distance improves performance.

This claim is not accepted as one indivisible fact. It is split into separately
verifiable questions:

1. Which shadow work is performed on the CPU?
2. Which functions select lights, casters, receivers, and frusta?
3. Which functions build shadow render passes and draw lists?
4. Which work is submitted through Bethesda task or render-job systems?
5. Which work is forced onto the main or render thread?
6. Does one coordinator serialize work that could otherwise be parallel?
7. Is the downtown cost dominated by directional shadows, local shadowed
   lights, draw-call construction, submission, GPU rasterization, or several
   of these together?
8. Which costs scale with shadow distance, object density, light density,
   cascade count, focus shadows, resolution, and update frequency?

The user-specified target includes a 16-core/32-thread CPU and an RTX 4090.
The overhaul must preserve current shadow quality and should recover enough
verified headroom for optional quality increases. Lowering distance,
resolution, cascade count, caster coverage, or filter quality is not an
acceptable optimization for this goal.

## Blind-verification adaptation

The workspace forbids subagents. Each binary wave therefore uses a local
blind sequence:

1. record only raw identifiers and callers;
2. decompile/disassemble before reading an existing label;
3. write a neutral behavior description and proposed name;
4. record at least one counter-interpretation;
5. compare with existing labels or the central claim only after the raw
   analysis;
6. assign `CONFIRMED`, `PARTIAL`, `DISPUTE`, or `INCONCLUSIVE`.

Every struct offset requires two independent access witnesses. Array strides
require three witnesses. Threading claims require task-enqueue, task-execute,
and caller-thread evidence; a function name or coordinator alone is not
sufficient.

## Evidence categories

| Category | Required evidence |
|---|---|
| Function identity | decompilation, callers, callees, data/string use |
| Struct field | two independent readers/writers with compatible types |
| Array stride | three independent index calculations |
| Thread ownership | enqueue site, worker/executor site, synchronization or thread assertion |
| Performance scaling | loop bounds and inputs tied to lights, geometry, distance, cascades, or resolution |
| GPU cost | render-target dimensions/formats, draw counts, pass count, shaders, filtering/sampling |
| Cross-binary claim | independently recovered FO4VR and flat evidence |

## Wave schedule

### Wave 0 — Evidence inventory and vocabulary

Priority: high.

- Inventory existing GPFIX shadow captures and local documentation.
- Inventory Community Shaders `native_shadows` and focus-shadow sources.
- Inventory CommonLibF4VR shadow RTTI/vtable/type names.
- Build a neutral glossary: directional, cascade, focus, frustum, parabolic,
  local/omnidirectional, caster, receiver, pass, accumulator, task, map,
  filter, and composite.

Success: no architectural conclusion; only raw evidence sources and terms.

### Wave 1 — FO4VR shadow object model

Priority: critical.

- Recover `BSShadowLight` family vtables and virtual behavior.
- Recover directional, frustum, and parabolic light object layouts.
- Identify shadow-scene containers, ownership, lifetimes, and iteration
  structures.
- Identify directional cascade and focus-shadow data owners.

Success: two-witness field table and object-lifetime graph.

### Wave 2 — FO4VR CPU pipeline and threading

Priority: critical.

- Trace from world/light update into shadow eligibility and frustum creation.
- Trace caster/receiver culling and render-pass construction.
- Trace accumulator/draw-list preparation.
- Trace task creation, queueing, execution, waits, and render-thread
  submission.
- Identify all serial loops and all existing worker-thread boundaries.

Success: thread-annotated call graph and a verdict on each part of the
single-core claim.

### Wave 3 — FO4VR cost-scaling model

Priority: critical.

- Directional cascade count, split distances, and update frequency.
- Focus-shadow count and per-map resolution.
- Local shadowed-light count, influence/culling radius, cube/parabolic face
  count, and update frequency.
- Geometry/pass count per light/frustum.
- Alpha-tested foliage and object-class costs.
- Indoor/outdoor and dense-city differences.

Success: equations or bounded relationships tying settings and scene content
to CPU and GPU work.

### Wave 4 — Flat Fallout 4 comparison

Priority: high.

- Repeat Waves 1–3 at matching architectural boundaries.
- Compare task topology, data layouts, loops, culling, update policy, and
  renderer submission.
- Identify flat-only or VR-only behavior.

Success: explicit shared/different table. Flat findings never override
conflicting FO4VR evidence.

### Wave 5 — GPU shadow pipeline

Priority: high.

- Shadow-map allocations, formats, array sizes, and resolution.
- Depth-only shader permutations and draw counts.
- Cascade/focus/local map copy or resolve passes.
- Filtering method, sample counts, and lighting-consumer bindings.
- Redundant or over-sized resources, redundant clears/copies, and state
  changes.

Success: pass/resource graph with GPU bandwidth, raster, and sampling risks.

### Wave 6 — Existing controls and current implementations

Priority: medium.

- Map INI/game settings to exact consumers.
- Determine which settings require restart or allocation rebuild.
- Audit Community Shaders `native_shadows` only after binary recovery.
- Audit GPFIX focus-shadow work for reusable capture and task evidence.

Success: verified control matrix and reference comparison.

### Wave 7 — Overhaul designs

Priority: critical.

For each design, document:

- invariant and owner;
- CPU and GPU savings mechanism;
- expected gain and scenes affected;
- fidelity effect;
- threading and lifetime model;
- engine hooks/resources required;
- compatibility risks;
- failure behavior and rollback;
- validation and profiling requirements.

Candidate families to investigate, not assume:

- parallel shadow-caster visibility and pass construction;
- per-light or per-frustum job decomposition;
- immutable snapshot/double-buffered shadow work submission;
- cached static-caster lists and invalidation;
- staggered local-light updates with motion/dirty tracking;
- temporal shadow-map reuse;
- more selective light and caster culling;
- directional-cascade stabilization and update policy;
- shadow-map atlasing/resource pooling;
- draw-call sorting, instancing, and indirect submission feasibility;
- alpha-tested foliage specialization;
- GPU-driven culling or map generation feasibility;
- adaptive quality that preserves visible resolution and only removes
  provably redundant work.

### Wave 8 — Validation plan and recommendation

Priority: critical.

- CPU profiler markers and per-stage wall time.
- thread utilization and queue-wait measurements.
- draw/pass/light/caster counters.
- asynchronous GPU timings.
- image and headset stereo-quality comparisons.
- downtown, dense interior, open world, combat, settlement, and weather
  scenes.
- correctness during cell loads, light changes, moving casters, time-of-day
  changes, and device reset.

Success: ranked implementation roadmap with no unapproved fidelity tradeoff.

## Research files

- `SHADOW_PERFORMANCE_RESEARCH_PLAN.md` — plan and scope.
- `SHADOW_PIPELINE_REVERSE_ENGINEERING.md` — raw binary evidence, call graphs,
  object layouts, threading, and verdicts.
- `SHADOW_PERFORMANCE_COST_MODEL.md` — CPU/GPU scaling and controls.
- `SHADOW_OVERHAUL_DESIGNS.md` — ranked design options and validation.
- `SHADOW_PROFILING_AND_VALIDATION_PLAN.md` — exact hook boundaries, metrics,
  controlled scene matrix, equivalence capture, and acceptance criteria.
- `SHADOW_MODERN_CPU_SCALING.md` — fixed four-participant limit, separate
  three-worker dynamic scan, reserved 69-column accumulator layout, scalable
  scheduler/lane-merge designs, and quality-headroom policy.
- `SHADOW_OCCLUSION_AND_DRAW_REDUCTION.md` — existing visibility systems,
  conservative shadow-caster rejection, ground-layer validation, batching,
  and draw-count reduction.
- `SHADOW_ADAPTIVE_TESSELLATION.md` — stock HS/DS census, shadow-space adaptive
  factor design, risks, and GPU acceptance criteria.
- `SHADOW_TEMPORAL_PARTITIONING.md` — corrected FO4VR primary/secondary
  accumulator semantics, frame-delay scheduler, resource rotation, and safe
  fused-classifier design.
- `SHADOW_LOCAL_AND_FOCUS_LIGHTS.md` — one/two-map local-light topology,
  serialized global parabolic culling, quadratic portal deduplication, and
  safe worker-context design.
- `SHADOW_MEMORY_AND_SUBMISSION.md` — per-map allocations, memory-latency
  causes, render-queue serialization, pooling, and draw-batching constraints.
- `SHADOW_TILED_LIGHTING.md` — verified dormant 8x8 tiled deferred-lighting
  path, five VR gates, expected cost movement, and stereo validation.
- `SHADOW_ATLAS_AND_CLEAR_COST.md` — captured 512 MiB depth array, confirmed
  complete-slice clear path, target ownership, copy boundary, and safe
  alternatives.
- `SHADOW_OVERHAUL_ROADMAP.md` — corrected diagnosis, phased implementation
  program, rejected shortcuts, bottleneck movement, and next action.
- `SHADOW_SCENE_TRAVERSAL.md` — three serial packed lanes, `0x3A70` pages,
  cross-page group state, cache costs, and safe chunk boundaries.
- `SHADOW_PASS_EXPANSION.md` — mode-16/17 shared handler, linked pass lists,
  69-slot bucket layout, fused expansion, caching, and batching constraints.
- `SHADOW_LIGHTSPACE_OCCLUSION_DESIGN.md` — conservative static proxies,
  coverage/depth math, duplicate-ground handling, CPU architecture, and
  fail-open validation.
- `SHADOW_FLAT_VR_COMPARISON.md` — independently verified shared limits,
  binary-specific topology, portable designs, and forbidden layout assumptions.
- `SHADOW_MAP_REUSE_AND_INVALIDATION.md` — cached-candidate versus cached-depth
  distinction, light-family reuse policy, generation journals, and fail-open
  invalidation requirements.
- `SHADOW_DRAW_CALL_REDUCTION.md` — exact instance compatibility, pass
  descriptor reuse, D3D11 submission ownership, terrain-layer handling, and
  runtime draw-census requirements.
- `SHADOW_FILTERING_AND_SAMPLING.md` — exact directional and focus PCF kernels,
  sample-cost bounds, gather reconstruction, shared-factor feasibility, and
  stereo quality constraints.
- `SHADOW_CASTER_ADMISSION.md` — exact flat/VR accumulator admission boundary,
  caster families, instance-group behavior, decal rejection, and the runtime
  proof required for overlapping ground representations.
- `SHADOW_DISTANCE_SCALING.md` — cascade-mask threshold, shared-query distance
  clamp, split-distance construction, and controlled distance-sweep contract.
- `SHADOW_PHASE0_PROFILER_DESIGN.md` — exact hook scopes, bounded thread-local
  counters, caster/pass/draw attribution, GPU query policy, ground-layer
  diagnostics, overhead calibration, and first implementation slice.
- `SHADOW_ALPHA_TESTED_CASTERS.md` — flat/VR NiAlphaProperty admission,
  technique key, exact-instancing constraints, rejected quality shortcuts, and
  runtime cost census.
- `SHADOW_D3D11_COMMAND_RECORDING.md` — SDK-verified context vtable offsets,
  immediate-context ownership, dormant VR deferred-context constructor,
  global renderer-state race, and safe ordered command-list design.
- `SHADOW_RESEARCH_GAP_LEDGER.md` — remaining static recovery, runtime-only
  measurements, implementation authorization boundary, and research
  completion gates.
- `SHADOW_BURROW_GROUND_ASSET_AUDIT.md` — vanilla molerat/mirelurk overlapping
  burrow surfaces, controller ownership, geometry sizes, and cast-shadow flag
  split.

## Current status

- FO4VR Ghidra preflight: passed at independently established function
  `0x1429126C0`.
- Flat Ghidra preflight: passed; database entry is `0x142937000` and standard
  Fallout/Steam/Win32 imports are present.
- The total-pipeline single-core claim is disputed. FO4VR uses PPL preparation,
  but shadow tasks have a fixed one-unit-per-map granularity and all renderer
  callables pass through one `RenderSubmissionThread`.
- FO4VR has a dormant deferred-context constructor at `0x141D99200`, but the
  recovered shadow path explicitly selects the immediate context. The active
  renderer-state pointers are global, so stock context switching cannot be
  used concurrently. Deferred command recording is a later measured design,
  not an existing shadow path.
- The flat and VR builds share shadow-light families but already differ in
  entry layout, accumulator size, directional setup, and recovered task
  topology.
- The FO4VR directional primary/secondary accumulators are a two-stage
  temporal classifier and renderer partition, not proved duplicate eye maps.
  Pointer aliasing is not a safe map-sharing optimization.
- Flat post-Umbra conversion is recovered: one shared pre-cull result is
  serially materialized into a `BSCullingGroup`, then accumulated once per
  cascade. It is conceptually fusible but not layout-compatible with FO4VR.
- Immediate/common-renderer entries request a complete selected-slice DSV
  clear, and queued frustum/parabolic maps clear their complete target-7 slice.
  Queued directional maps instead incrementally build primary depth in `0x10`,
  rotate it into completed-primary role `0xF`, copy the complete `0xF` slice
  into composite `0xE`, and render the secondary partition on top.
- Orthographic filter values `0..5` map exactly to no feature or technique bits
  `19..23` through FO4VR `0x14292F270`. Exact DXBC identities for every value
  remain a bounded runtime-capture item.
- The VR caster/pass collector is `0x14281C730`. It rejects decals, preserves a
  dedicated `BSInstanceGroup` path, and delegates ordinary geometry to
  property shadow-pass generation. The flat collector at `0x14282D800` also
  has a Flex debris specialization that is absent from the recovered VR path.
- Shadow query setup `0x142842E60` clamps its shared multi-cascade query by the
  renderer distance cache before Umbra result processing. Directional producer
  `0x14290DBD0` uses the same outer limit to construct split geometry. The
  mechanism behind shadow-distance performance sensitivity is confirmed;
  stage slopes still require runtime measurement.
- Accepted-job pass generation is already concurrent under TLS capture. Its
  first-stream pass refresh is protected by the pass-state lock in
  `0x141DABC60`, so stable worker chunks can replay to exclusive reserved
  accumulator lanes. Only the special aggregate stream remains coordinator
  ordered.
- Prepared shadow packets receive no later material sort. Parallel preparation
  writes back by stable index; run construction and submission preserve the
  earlier `(pass+0x08, pass+0x48)` order and the presented order of full ties.
- Legacy `CopyShadowMapToArray` exists in VR and flat, but every recovered VR
  range and direct imagespace dispatcher excludes its effect index `0x4F`.
  A runtime method-hit counter is required before assigning it any frame cost.
- Conservative cache invalidation can use public cell and reference
  attach/detach events, shader-property pass-clear generations, and the
  recovered `BGSStaticCollection` resource lifetime. The first safe cache
  retains live per-frame transforms and stock spatial predicates rather than
  requiring a complete transform-mutator hook set.
- Static/dynamic depth must be combined before PCF. Combining two already
  filtered shadow factors is not exact. The smallest correctness surface is a
  region-scoped static-depth publication followed by stock dynamic draws and
  the unchanged stock consumer.
- Vanilla molerat and mirelurk ambush furniture does contain two overlapping
  ground-like meshes, but only the stable mound sets embedded
  `Cast_Shadows`; the animated rolling/slide layer clears it. This disputes a
  blanket duplicate-burrow-shadow claim while leaving runtime overrides and
  unrelated landscape/LOD overlap to the profiler.
- Stock FO4VR already auto-instances a selective rigid BSLighting subset. Its
  key combines geometry identity with a hash of material, selected textures,
  alpha state, and feature bits. One group supports 150 96-byte records and
  existing instanced shadow permutations. Remaining draw-reduction estimates
  must exclude stock groups and test a narrower opaque shadow-pass key.
- All remaining high-impact uncertainties require Phase 0 runtime evidence:
  dominant stage timings, actual clear/copy cost, draw/caster census, duplicate
  ground-layer contribution, active shadow HS/DS bindings, and per-filter DXBC
  identities.

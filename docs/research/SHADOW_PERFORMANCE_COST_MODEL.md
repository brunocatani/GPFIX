# Fallout 4 VR Shadow Performance Cost Model

**Status:** evidence collection active

## CPU stages

| Stage | Thread owner | Scaling inputs | Evidence | Status |
|---|---|---|---|---|
| Light eligibility | serial frame coordinator | visible and shadow-enabled lights | local loop in `0x142846D60`, update virtual `+0x78`, portal/multibound tests | CONFIRMED owner and order |
| Precomputed shadow visibility | two hard-coded five-worker pools; shared result-bitset lock | five result slices × query candidates; up to five chunks per large slice | `0x14277BE20`, `0x14277D010`, `0x14277EFD0` | CONFIRMED fixed-width parallel stage |
| Cascade split materialization | one AABB-to-cascade mask, then one reentrant lock and packed append per relevant object-cascade pair; append writes object, four-float bounds, and five classification bytes into one of four paged lanes | Umbra-visible objects × intersecting selected cascades | `0x1427E05F0`, `0x1427E1ED0`, `0x1428E9C30`, `0x1427E0760`, `0x141D4F840`, `0x141D52020` | CONFIRMED lock-contended stage; no stock context merge recovered |
| Shadow-frustum creation/update | serial producers and coordinator; downstream work queued | cascades, focus lights, local lights | `0x14290DBD0`, `0x1429126C0`, local frustum `0x142912D00`, parabolic `0x1429158A0` | CONFIRMED mapped families; timing pending |
| Caster classification/job capture | synchronous frame coordinator | selected cascades × scene blocks × objects per block × temporal partitions | `0x14290D640` -> `0x141D4CF30` -> `0x141D4F0E0`/`0x141D4F490` | CONFIRMED serial loop |
| Packed lane traversal | three lanes run sequentially; grouped runs can cross `0x3A70` pages | packed records, group lengths, selected outputs, cache misses | `0x141D4CF30`, `0x141D4F0E0`, `0x141D4F490` | CONFIRMED serial capture topology |
| Accepted-object accumulator work | three worker jobs plus calling thread when enabled | accepted objects and material/pass complexity | `0x14281BD40`, capture `0x1428758C0`, dispatch `0x142875600`, worker `0x142875A70` | CONFIRMED four-way mode |
| Registered dynamic-shadow-object scan | separate three-worker pool overlaps coordinator packed-list materialization; one-object atomic claims | registered handles, resolved dynamic casters, accumulator complexity | kickoff `0x142875720`, worker `0x1428757B0`, wait `0x142875790`, integration `0x1427E0E10/0x1427E0F40` | CONFIRMED fixed-width parallel stage |
| Pass expansion/bucketing | mode-16/17 shared handler; linked passes appended to 69-slot category grids | accepted geometry × linked passes × repeated outputs | `0x14281C730`, `0x142813740` | CONFIRMED CPU hot path |
| Worker-to-accumulator pass merge | serial job-order merge calls the frame-stamped pass update helper again for every generated first-stream record before destination append | generated pass records; normally stamp-current but still pays TLS, thread-ID, spinlock, and pointer costs | `0x142875BA0` -> `0x14281E760` -> `0x142813740` -> `0x141DABC60` | CONFIRMED serial replay; safe design retains the locked refresh but distributes first-stream appends across exclusive stable lanes |
| Accumulation result merge | calling/coordinator thread | accepted jobs and generated pass records | `0x142875BA0` | CONFIRMED serial merge |
| Local/focus collection | synchronous outer traversal; same four-way accepted-object mode | shadowed lights × entries/faces × portal lists × scene objects | `0x142931660` -> `0x141D4CF30` | CONFIRMED mixed serial/parallel |
| Portal-list duplicate removal | synchronous local/focus collector | `n*(n-1)/2` pointer comparisons in the all-unique case | nested previous-pointer scan in `0x142931660` | CONFIRMED serial quadratic stage |
| Parabolic-light caster culling | synchronous coordinator using one global mutable process | one or two maps × eligible parabolic lights × cells/objects | `0x142915FA0`, global process `0x14689B6A0` | CONFIRMED serialized owner |
| Render-pass construction | PPL pool; shadow granularity is one unit per map | shadow-map count, but not nodes inside one map | shadow helper `0x1428BC4B0` fixes count `1`; generic scene `0x14281E000` supplies total node count | CONFIRMED coarse parallelism |
| Draw-list sorting | likely inside preparation or execution; exact boundary pending | accepted geometry and material passes | worker and execution paths identified | INCONCLUSIVE |
| Shadow task execution | mutex/CV renderer queue plus PPL preparation | queued shadow maps and render nodes | `0x1428BC4B0`, `0x1428CB530`, `0x1428AA8D0` | PARTIAL |
| Prepared pass-to-draw expansion | one ordered range dispatcher; ordinary geometry switch or serial bulk packet loop; one packet can contain several draw ranges | prepared passes, geometry types, packet count, draw ranges, instance groups, combined segments | `0x1428AA8D0`, `0x142891040`, `0x1428909C0`, `0x141D97AA0`, `0x141DA51E0`; SDK-verified Draw offsets | CONFIRMED topology, multiplicity, and API identities; runtime counts pending |
| Per-map task allocation | general engine heap on producer; freed after queued consumption | submitted map count; `0x4C0` task plus callable storage per map | `0x1428BC4B0`, `0x1428CB530` | CONFIRMED topology; cost unmeasured |
| D3D draw submission | one dedicated `RenderSubmissionThread` | all queued renderer callables, draw/pass count | init `0x1428BBA10`, entry `0x1428BB990`, serial drain `0x1428C97F0` | CONFIRMED serialized boundary |
| Umbra dynamic-shadow candidate query | query path selectable by byte `0x1439198E0`; later result work uses fixed pools | candidate count, returned indices, query complexity | `0x142780D40` -> `0x1428ED5F0` | CONFIRMED behavior; setting-name association PARTIAL |

## GPU stages

| Stage | Resources/work | Scaling inputs | Evidence | Status |
|---|---|---|---|---|
| Shadow depth raster | directional texture arrays plus local/focus maps | resolution squared × layers/maps × accepted draw geometry | allocation setup in `0x1428A4A60`; entry producers and accumulators | PARTIAL |
| Map clear | immediate renderer `0x142931940`; queued setup `0x142932720`; target flush `0x141D9B190` | complete selected DSV subresource when mode 0/1/5 requests a clear | queued frustum/parabolic maps clear once; directional clears in-progress `0x10` at interval start; captured focus slice is 128 MiB logical area | family and temporal-mode dependent | CONFIRMED control/scope; GPU time pending |
| Directional temporal copy | queued callable `0x1429327C0`; depth copy wrapper `0x141DBAC50` | one complete completed-primary slice copied for each queued directional entry | source `0xF`, destination composite `0xE`, same cascade slice; logical source+destination traffic is `4 * resolution^2` bytes for D16 | every queued directional composite; swap with `0x10` only at rotation boundary | CONFIRMED static contract; frequency/GPU time pending |
| Legacy map copy shader | `BSImagespaceShaderCopyShadowMapToArray` | resolution squared × actual executions | VR render is `0x1427DA730` and requests a full target-slice clear | unknown current executions | PARTIAL; runtime identity count pending |
| Large atlas clear | captured focus resource is 8192x8192x4 R16; DSV exposes one slice | clear count × 128 MiB per complete slice if hardware full-subresource clears are used | existing GPFIX runtime descriptor capture | resource CONFIRMED; clear behavior INCONCLUSIVE |
| Filtering | orthographic filter setting and comparison sampling | kernel taps × shaded pixels; split blend can sample two cascades | existing active-shader audit in `PITCH_DEPENDENT_SHADOWS.md` | PARTIAL |
| Lighting sampling | active directional consumer uses comparison-sampled array | 3x3 PCF, doubled near cascade blend, per shaded eye pixel | active shader audit | CONFIRMED directional consumer behavior |
| Focus-shadow sampling | exact 19,504-byte DFLight consumer uses two comparison samples per eight loop iterations | affected pixels × 16 Poisson PCF samples | byte-identical shader aliases 3019/3156, FNV `F4EBA56324D74051` | CONFIRMED active identity and kernel |
| Tiled deferred lighting | dormant 8x8 tile buffers and VR-gated execution | visible lights per tile, tile count, list-build/dispatch overhead | `0x142889A80`, gates at RVAs `0x2889ACF`, `0x2889B62`, `0x28A5A86`, `0x28A5BCC`, `0x27EE5CC` | CONFIRMED path; performance unmeasured |
| Tessellated caster amplification | unknown by shadow pass subfamily | active HS/DS bindings and generated primitives | all 69 BSLighting HS permutations require bit `0x200` clear, but the verified shadow generator sets that bit only on some returned passes | INCONCLUSIVE; runtime binding capture required |

## Setting-to-cost matrix

| Setting | Exact consumer | CPU effect | GPU effect | Apply boundary | Status |
|---|---|---|---|---|---|
| Shadow distance | `0x142842E60` clamps the shared query by renderer settings `+0x100`; `0x14290DBD0` constructs outer splits; `0x143924808` is the close/far blend boundary | larger query/split volumes can increase query results, object-cascade appends, serial traversal, jobs, passes, merge, and submission | larger covered area, draws, triangles, and depth raster | per-frame mask/query/cascade setup | CONFIRMED mechanism; exact count/time curve pending |
| Directional splits | `0x14290DBD0` constructs split distances from the shared outer limit; `0x143924808` is the close/far blend boundary | selected cascades and configured split geometry multiply object masks and traversal outputs | covered depth area and cascade map work | per-frame directional producer | CONFIRMED mechanism; runtime cost slope pending |
| Cascade selection mask | `0x14284E9E0` writes `0x146885CC4` | selected cascades multiply traversal, accumulation, and submission | selected cascades multiply map raster and later sampling availability | per frame | CONFIRMED stock pattern `3,5,3,9`; full-mask extension costs more |
| Focus-shadow maximum | pool init `0x142840C40`, selection `0x14284F130`, coordinator `0x142846D60` | up to four complete focus producer/collection/map paths; normal and dialogue caps are separately selected | up to four focus depth maps and 16-sample affected-pixel consumers | pool allocated once; selected wrappers reused and updated per frame | CONFIRMED hard maximum four and per-selected-map multiplication |
| Shadow-map resolution | global `0x1439266F0`; renderer settings cache | little direct traversal effect; can alter pass/raster setup | quadratic pixel, bandwidth, clear, copy, and filter cost | startup resource allocation; local lights also evaluate it per update | PARTIAL |
| Directional filtering | cached orthographic setting at renderer state `+0x190`; converter `0x14292F270` | no caster-traversal effect | value 0 adds no feature; values 1..5 select bits 19..23; active consumer uses 3x3 comparison PCF and overlap can evaluate two cascades | DFLight technique-key construction | setting-to-feature CONFIRMED; feature-to-all-DXBC identities pending |
| Local shadow filtering | `uiShadowFilter:Display`; shared feature converter | no proved caster-traversal effect | local range 0..3 selects none or bits 19..21; exact focus consumer uses 16 Poisson PCF samples | local DFLight technique-key construction | setting-to-feature CONFIRMED; other resolved kernels pending |

## Candidate measurements

- lights considered, accepted, and rejected per frame;
- shadow frusta created, reused, and destroyed;
- caster objects visited and accepted per frustum;
- render passes and draws per shadow map;
- CPU time per stage and thread;
- queue wait and synchronization time;
- maps updated versus reused;
- shadow pixels rasterized and alpha-tested;
- GPU time per shadow family;
- memory and bandwidth for shadow resources.

## Directional outer-walk model

For `S` selected cascades and update delay `D`, the recovered temporal path
performs `S*(D+1)` outer scene walks over `D` frames: two per cascade on the
scheduled update frame and one per cascade on every other frame. A fused
temporal partition removes `S` of those walks. A fused all-cascade classifier
can reduce the container walks to `D` while retaining all `S` per-object
cascade tests. See `SHADOW_TEMPORAL_PARTITIONING.md` for the derivation and
limits.

## Resolution and local-light adaptation findings

- `0x1428A4A60` constructs directional shadow resources with width and height
  both taken from global `0x1439266F0`. The array/layer count is taken from
  cascade-count global `0x143924818`.
- Resource IDs `0xE`, `0xF`, and `0x10` are configured with those same
  dimensions and layer count. Their exact depth/copy/filter roles require the
  resource-binding graph before memory totals can be stated.
- Frustum-light update code in the function beginning near `0x142912F00`
  reads the same global maximum resolution, reduces the local map resolution
  with distance, clamps it to the maximum, and enforces a minimum of `128`.
  Fallout 4 VR therefore already has distance-adaptive resolution for at least
  this local-shadow family.
- Directional shadows do not obtain that local-light resolution falloff. Their
  principal scalable controls are global resolution, cascade count, distance,
  and accepted caster/pass count.

The existing local resolution policy should be preserved or improved rather
than replaced with a fixed low resolution. A no-fidelity-loss CPU overhaul
should first target redundant traversal and update work; resolution reduction
is a visible quality tradeoff.

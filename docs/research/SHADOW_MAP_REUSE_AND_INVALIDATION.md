# FO4VR Shadow-Map Reuse and Invalidation

**Status:** static architecture, directional copy/rotation, and local-light
per-frame rebuild contract recovered; runtime frequency and GPU cost pending  
**Goal:** eliminate unchanged work without stale, missing, or lower-quality
shadows

## Result

FO4VR has temporal directional resource rotation and a cached-candidate path
for frustum lights. No recovered path proves complete, exact shadow-map reuse
for unchanged local lights. “Cached candidates” must not be interpreted as
“cached depth.”

The safest reuse architecture differs by light family:

- directional cascades: cache immutable scene classification and draw packets
  first; camera-relative matrices usually prevent arbitrary depth-texture reuse;
- stationary frustum/parabolic lights: cache static-caster depth and render
  dynamic casters over it when all map inputs remain compatible;
- moving or animated lights: retain stock updates unless exact generations
  prove reuse;
- focus shadows: treat the player, actors, equipment, animation, and dialogue
  state as dynamic.

## Recovered light interface

The base `BSShadowLight` vtable is `0x1430C0EB8`. Relevant derived vtables are:

- `BSShadowFrustumLight`: `0x1430BEED8`;
- `BSShadowParabolicLight`: `0x1430BF018`.

For frustum lights:

- vfunction 10: `0x142912400`, candidate collection;
- vfunction 11: `0x1429124B0`, render/preparation path through
  `0x1429318F0 -> 0x142931940`;
- vfunction 12: `0x142912500`, task/submission-oriented path through
  `0x142931C00 -> 0x142931C50`;
- vfunction 16: `0x142912D00`, visibility, camera, resolution, and eligibility
  update.

For parabolic lights:

- vfunction 10: `0x142915FA0`, scene/portal culling through the global
  parabolic process;
- vfunction 11: `0x142916260`, selected-entry preparation;
- vfunction 12: `0x142916330`, selected-entry task/submission path;
- vfunction 16: `0x1429158A0`, per-entry frame/camera/resolution and eligibility
  update.

The frame coordinator `0x142846D60` uses these exact derived virtual slots for
each local shadow-light candidate:

1. `+0x78` (`vfunction16`): update the light camera, distance-scaled map
   resolution, visibility, and eligibility;
2. `+0x48` (`vfunction10`): collect accepted caster candidates;
3. `+0x58` (`vfunction12`): queue map preparation for selected entries.

The `+0x78` call occurs inside the active local-light loop, before the portal
and visibility admission tests. Every candidate that survives the tests then
continues through collection and queued preparation. No complete
light-plus-caster dirty-generation comparison is present between these stages.

The derived vtable index is not ambiguous: the VR frustum vtable at
`0x1430BEED8` and parabolic vtable at `0x1430BF018` both place
`vfunction10/12/16` at byte offsets `+0x48/+0x58/+0x78`. Flat Fallout 4 uses
the same functional sequence with one fewer base virtual: its frustum and
parabolic update methods are `vfunction15` at `0x1428D9E40` and
`0x1428DADD0`.

## Local-light maps are rebuilt, not reused

The local-light update functions do not compare the current state with a
completed-map fingerprint.

`BSShadowFrustumLight::vfunction16` at `0x142912D00`:

- resets the active slot to `0xFF` at entry;
- optionally copies the current light transform and rebuilds its projection;
- creates the accumulator only when absent, but reuses that object as a work
  container rather than as proof of valid depth;
- recomputes a distance-scaled map resolution on every invocation, clamped to
  at least `128`;
- recomputes camera scale and visibility, then returns active or rejected.

`BSShadowParabolicLight::vfunction16` at `0x1429158A0` does the equivalent work
for one or two `0x110`-byte entries. It refreshes transforms, culling volume,
entry resolution, viewport state, and eligibility. It has no prior-transform,
prior-projection, caster-generation, or completed-depth equality gate.

For every selected entry, frustum `vfunction12` at `0x142912500` and parabolic
`vfunction12` at `0x142916330` reach `0x142931C50`. That helper:

- releases the previous transient owner list at light `+0x1B8/+0x1C8`;
- binds the current camera and accumulator;
- enqueues render setup and map work on the existing queue;
- updates the output transform after preparation.

Thus, a persistent camera, accumulator, or target identifier is not a map
reuse signal. Stock FO4VR schedules new local shadow-map work for every active
entry each frame. A two-sided parabolic light can schedule two entries.

The local entry target identifier is also not unique ownership. Constructor
helper `0x141DB9CF0` returns the constant target ID `7`; frustum and parabolic
entries share that renderer target family. Common renderer `0x142931940`
binds the entry target/slice and viewport before submitting its accumulator,
then computes the output transform. A reuse layer must own a stable allocation
or copy the static result into the currently assigned entry region. Retaining
only target ID `7` would allow one light to consume another light's region.

Target ownership is further split by the recovered publication shader. Target
ID `6` is a one-slice scratch shadow resource; ID `7` is the multi-slice array.
`BSImagespaceShaderCopyShadowMapToArray` selects the destination ID-7 slice
from a separate parameter field `+0x88`, not from the source entry. A reusable
local/focus map must therefore key the final published slice and publication
generation, not only entry target/slice fields.

## Cached frustum candidates are not cached depth

`BSShadowFrustumLight::vfunction10` at `0x142912400` has two paths:

1. if frustum field `+0x1F8` is null, call shared collector `0x142931660`;
2. if it is non-null, walk `0x20`-byte cached records from source
   `+0x1A8/+0x1B8` and submit accepted object pointers to accumulator callback
   `+0x160`.

This path avoids rebuilding part of the candidate source. It still feeds the
accumulator and pass-generation path. It does not skip the shadow render, and
it does not validate a persistent depth texture.

## Directional reuse already present

Directional maps use a multi-frame schedule controlled by:

- frame counter `0x1465A2B48`;
- next-update frame `0x146885CCC`;
- update-due byte `0x14392D0A0`;
- pre-update byte `0x14689BA38`;
- selected cascade mask `0x146885CC4`.

Camera copy `0x14290F740` and resource setup callables retain previous state
across the schedule. The exact depth roles are:

- target `0xF`: completed primary temporal map;
- target `0x10`: alternate/in-progress primary temporal map;
- target `0xE`: per-frame composite destination.

At update-interval start, queued setup `0x142932720` clears the complete
`0x10` slice and the primary partition is accumulated into it over the
interval. At the rotation boundary, `0x1429327C0` swaps `0xF` and `0x10`, then
copies the complete new `0xF` slice into `0xE`. The secondary partition renders
on top of `0xE`.

This is temporal reuse by policy, not proof that the map is unchanged. A new
cache must preserve the exact cadence and cannot silently add more stale
frames.

Directional cascade matrices are camera-relative. Head/player movement,
world-origin changes, sun direction, split distances, stereo receiver union,
and atlas allocation can all alter the required map even when every caster is
static. Therefore complete directional depth reuse is not the first safe
optimization.

### Quality-neutral copy-reduction candidates

The complete `0xF -> 0xE` copy is a measurable GPU target. It cannot simply be
removed because `0xF` must retain the completed primary map while `0xE` is
modified by the secondary partition.

Safe candidates, gated by exact equivalence, are:

1. Skip the copy and secondary draw when all primary/composite inputs and the
   composite generation already match. This requires complete invalidation,
   not a light-only dirty bit.
2. Keep primary and secondary depth separately and reproduce the exact nearest
   comparison in the consumer. This avoids the copy but adds texture/filter
   work and must reproduce stock PCF and cascade overlap exactly.
3. Preserve a completed composite generation and rebuild only when the
   secondary membership or primary generation changes. Removed or moved
   secondary casters force a rebuild because stale depth cannot be erased
   selectively.
4. Use a dedicated exact depth-minimum composition pass only if it is faster
   than the hardware copy plus secondary raster and preserves D16 comparison
   semantics. D3D11 does not permit ordinary UAV writes to a depth-stencil
   texture, so this requires a different resource representation and is not a
   first-stage patch.

Aliasing targets `0xE`, `0xF`, and `0x10` is invalid. It would overwrite the
completed primary history, the in-progress build, or the secondary composite.

## First safe cache: immutable classification and draw packets

For static/precombined geometry, cache CPU-side shadow input records rather
than final depth:

- stable object or precombined-group identity;
- object-to-cascade candidate bound;
- material/pass descriptor generation;
- alpha-tested/two-sided/special-path classification;
- vertex/index buffers and draw range;
- transform generation;
- cell attachment and world-origin generation.

The first implementation should narrow this further: cache stable membership
and immutable descriptor identity, but do not cache the final world transform,
bound, visibility, fade, or light/cascade result. Read those values from the
live object and rerun the stock spatial predicates every frame. An unexpected
transform change then remains visible without requiring a transform-mutator
hook. The cache still avoids repeated scene-owner discovery, object-family
classification, material-family discovery, and descriptor construction.

This is a CPU descriptor cache, not an Umbra-result or completed-depth cache.
It may maintain a flat journal of attached candidates, but it must still apply
the current stock visibility/light-space admission before accumulation. A
missed or unknown descriptor generation fails open to the stock path for that
object.

Each frame still evaluates the current transform, bound, visibility/fade,
stock cascade mask, and light-space predicate. This removes repeated scene
graph discovery, family classification, and eligible descriptor/pass-list
work while allowing the shadow map to follow the headset/player and any
unexpected caster motion exactly.

Unknown, animated, skinned, destructible, settlement, procedural, or
material-changing geometry remains on the dynamic stock-compatible path.

### Recovered pass-cache invalidation boundary

VR `BSLightingShaderProperty` installs a virtual cached-pass clear routine at
`0x1427A52E0`. The routine:

- walks the property cache region from `+0x90` to `+0x190` in `0x20` byte
  groups;
- zeros each group header;
- clears two linked render-pass lists in every group through `0x14278E3E0`;
- releases the auxiliary pass owner at property `+0x190` when present.

The same list-clear helper is called from BSLighting pass generation when
material/fade/mode state invalidates a cached list. Water, effect, grass, and
other property families also call the helper through their own cache paths.

Two existing stamps are not mutation generations:

- the shadow collector writes the current frame to shader property `+0x60`
  when it obtains a pass list;
- pass-state update owner `+0xBC` records the frame in which its transient
  buffer/update work ran.

Neither stamp proves that a pass pointer remains alive or semantically
unchanged in the next frame. A pointer-only persistent descriptor cache is
unsafe.

Safe staged policy:

1. begin with a frame-local descriptor cache whose lifetime ends before any
   next-frame property mutation;
2. for persistent caching, add an external monotonic generation per shader
   property and increment it on every family-specific pass clear;
3. pair the generation with explicit property/object lifetime and cell detach
   ownership so pointer reuse cannot validate stale data;
4. never retain engine references merely to keep an unloaded cell alive;
5. rebuild or fail open when any generation source is missing.

Hooking only low-level list helper `0x14278E3E0` is insufficient by itself
because it receives the list owner, not an explicit shader-property identity.
Either recover the containing owner safely or observe the property-family
virtual clear/mutator boundaries.

### Recovered static-collection resource boundary

Flat PDB names identify the matching form and make the VR ownership path
recoverable without guessing. FO4VR `BGSStaticCollection` stores its loaded
collection-resource owner at form offset `+0xA8`. Its reset/destruction path
calls `0x1402E3200`, which:

- clears and releases every collection entry;
- destroys the collection owner;
- writes null to form `+0xA8`.

The form load path at `0x1402E2760` creates and populates this owner, while
post-load path `0x1402E2C20` can replace it as the combined model is
materialized. Flat has the same architecture at release helper `0x1402FD430`.

This is a valid monotonic generation boundary for descriptors derived from a
`BGSStaticCollection` resource. It is not a complete instance generation:
placed-reference enable state, attachment, instance transform, cell topology,
and world-origin state are owned elsewhere. Therefore a resource-generation
match can validate mesh/material identity only. It cannot, by itself, validate
a persistent map or a placed caster transform.

### Recovered cell and reference membership events

Local CommonLibF4VR defines two engine-owned lifecycle contracts that are
better invalidation boundaries than detouring generic scene functions:

- `CellAttachDetachEvent` contains `TESObjectCELL*` and one of
  `kPreAttach`, `kPostAttach`, `kPreDetach`, or `kPostDetach`. Its event source
  is `CellAttachDetachEventSourceSingleton`.
- `TESCellAttachDetachEvent` contains a retained `TESObjectREFR` pointer and an
  `attached` Boolean. `RegisterForCellAttachDetach` registers its sinks.

For a conservative journal, increment the affected cell generation on every
cell lifecycle phase and increment the affected reference/cell generation on
both reference attach and detach. Pre-detach invalidation occurs before scene
owners disappear; post-attach invalidation occurs after new contents become
available. Duplicate increments are harmless because generations are
monotonic and cache validation uses equality.

The callback must copy only stable form/cell identity and enqueue or increment
bounded state. It must not retain transient engine pointers beyond the event
contract. The event thread has not been proved, so the journal handoff must be
thread-safe and must not perform renderer work in the callback.

These events cover membership and lifetime, not every mutation of an attached
reference. Transform edits, destructible swaps, settlement manipulation, and
material animation still require their own generations or conservative
dynamic classification.

## Stationary local-light static depth

Frustum and parabolic lights can reuse static depth when the light projection
is stable. Use two logical layers:

1. persistent static-caster depth;
2. current-frame dynamic-caster depth.

The consumer must observe the nearest depth of both layers. Valid composition
methods depend on the recovered atlas/resource binding contract. Candidate
methods are:

- restore/copy a compatible static depth region, then render dynamic casters;
- sample static and dynamic depth separately and take the nearest value in the
  shadow consumer;
- combine the two sampleable depth resources into a target through an exact
  minimum-depth pass.

No method is selected until runtime resource capture proves format, atlas
region ownership, copy legality, synchronization, and filtering equivalence.

Do not combine two finished PCF factors with `min`. For one filter footprint,
hardware comparison sampling first compares receiver depth against each depth
texel and then filters those Boolean results. In general:

```text
min(PCF(staticDepth), PCF(dynamicDepth))
    != PCF(min(staticDepth, dynamicDepth))
```

The first expression can change edge coverage and is not stock-equivalent.
There are two exact architectures:

1. publish the cached static depth into the current active map region, then
   draw dynamic casters over it with the stock depth state and retain the stock
   consumer and PCF kernel;
2. in a replacement consumer, combine static and dynamic depth at every
   comparison tap before the original filter weights are applied.

Architecture 1 has the smaller correctness surface. A region-scoped depth
copy or depth-output composition draw is preferable to a complete 8192-square
array-slice copy. It must preserve the exact depth encoding, viewport, atlas
rectangle, untouched-region ownership, and transition order. Architecture 2
requires exact reconstruction of hardware comparison filtering, including
fractional texel phase, comparison function, address mode, border value, and
array layer. Merely sampling each map through stock PCF and combining the two
returned factors is rejected.

### Safe update-state machine

A quality-neutral local-light cache needs explicit states. A single `dirty`
byte is insufficient.

```text
Uninitialized
  -> BuildStatic
  -> ValidStatic(generation snapshot, map allocation)
  -> CompositeDynamic each required frame
  -> RebuildStatic on any static/projection/resource mismatch
  -> Retire on light, cell, device, or allocation lifetime end
```

The cache may skip static traversal and static raster only in `ValidStatic`.
It must still render current dynamic casters. If the engine cannot expose a
complete dynamic-caster influence list for the light, the optimization fails
open to the stock full rebuild.

Removed or moved static casters cannot be repaired by drawing more depth over
the old map. They require a clear and complete static rebuild. Added static
casters can be appended only if the persistent layer has not otherwise become
invalid and exact atlas ownership is unchanged.

### Resolution hysteresis requirement

Stock local resolution is recomputed from camera-to-light distance every
frame. Small motion near a quantization boundary can change the requested
resolution and invalidate an otherwise stationary map. A reuse implementation
may add hysteresis only if the resulting resolution never falls below the
stock request. Holding the larger of the old and requested allocations inside
a measured hysteresis band preserves or improves quality but can retain more
VRAM. Shrinking early is a quality tradeoff and needs explicit approval.

### First useful local-light optimization

Before persistent depth caching, cache the static caster classification and
draw packets by generation. This avoids the most repeated CPU work while the
engine continues to clear and render the correct current map. It has a smaller
invalidation surface than completed-depth reuse and does not require a shadow
consumer change.

## Required generations

A map or static layer is reusable only when every relevant generation matches.

### Light and projection

- light identity and lifetime;
- position, orientation, radius, shape, and projection parameters;
- one-sided/two-sided parabolic entry count;
- shadow resolution and atlas rectangle;
- near/far plane, depth bias, and filter/permutation;
- weather/time/sun generation where relevant.

### Scene and visibility

- attached cell and portal topology generation;
- precombined/previs generation;
- world-origin generation;
- settlement construction/destruction generation;
- static geometry transform/enable generation;
- material, alpha-test, two-sided, and pass-list generation.
- shader-property lifetime plus the recovered cached-pass clear generation;

### Dynamic casters

- actor/skeleton/skin generation;
- animation pose generation;
- equipment and weapon generation;
- movable rigid-body transform generation;
- doors, debris, destructibles, and scripted object generation;
- vegetation/wind deformation generation if it affects shadow depth.

Missing generation ownership fails open to normal rendering.

## Invalidation architecture

Do not scan all casters every frame to decide whether their map can be skipped;
that reproduces much of the cost. Maintain journals:

- one monotonic generation per cell/precombined group;
- one generation per light projection;
- one generation per material/pass owner;
- dynamic-caster lists registered by spatial cell/light influence;
- world-origin and device/resource generations.

At light preparation, compare a compact snapshot of these generations. A
changed generation rebuilds only the affected static layer or CPU packet
cache. Dynamic casters remain current every required frame.

## Risks that reject naive map caching

- A stationary light can have moving casters.
- An unchanged caster list can contain changed transforms or animation.
- An unchanged light matrix can reference a reallocated atlas region.
- Alpha-tested foliage can change through wind or material state.
- A world-origin shift changes matrices without changing gameplay positions.
- Portal/cell changes can add an off-screen caster whose shadow enters the
  receiver volume.
- Directional temporal rotation already has a quality contract; adding another
  delay can create visible lag.
- Copying only depth while filter metadata or atlas scale changes produces
  incorrect sampling.

## Runtime measurements required

- eligible versus actually rendered maps by family;
- local candidates entering `+0x78`, accepted by it, reaching `+0x48`, and
  reaching `+0x58`;
- consecutive-frame equality of light transform, projection, requested
  resolution, atlas rectangle, static generation, and dynamic generation;
- consecutive frames with identical light matrices and atlas rectangles;
- static/dynamic caster counts per map;
- candidate-cache hit rate for `0x142912400`;
- CPU time saved by cached candidates versus full collection;
- local-light static-depth reuse opportunities;
- resource IDs, DSV/SRV slices, atlas rectangles, clears, copies, and resolves;
- completed-primary, in-progress-primary, and composite generation IDs;
- depth identity against stock before and after dynamic composition;
- invalidation events during movement, combat, doors, settlements, weather,
  time changes, cell transitions, and world-origin shifts.

## Verdicts

| Claim | Verdict |
|---|---|
| FO4VR temporally retains directional resource state | `CONFIRMED` |
| Directional composition copies complete `0xF` slices to `0xE` | `CONFIRMED` |
| `0xE`, `0xF`, and `0x10` can be pointer-aliased safely | `DISPUTE` |
| Frustum cached-candidate path reuses a completed depth map | `DISPUTE` |
| Eligible local lights continue to map preparation | `CONFIRMED` |
| Active local entries have a stock completed-depth reuse gate | `DISPUTE` |
| Persistent accumulator identity proves persistent depth validity | `DISPUTE` |
| Flat and VR share the local-light rebuild architecture | `CONFIRMED` |
| Stock owns a complete caster dirty-generation fingerprint | `NOT RECOVERED` |
| `BGSStaticCollection` resource replacement has a VR invalidation boundary | `CONFIRMED` at load/post-load and `0x1402E3200` release |
| Static-collection form generation alone validates every placed instance | `DISPUTE` |
| Cell and reference scene membership has public event boundaries | `CONFIRMED` in local CommonLibF4VR |
| Attach/detach events cover transform and destructible mutations | `DISPUTE` |
| Blind full-map reuse is quality-neutral | `DISPUTE` |
| Static CPU classification caching is a safe first layer | `DESIGN`, subject to generation proof |
| Property `+0x60` or pass-state `+0xBC` is a persistent pass generation | `DISPUTE`; both are frame stamps |
| Persistent pass pointers are safe without clear/destructor observation | `DISPUTE` |
| Frame-local pass descriptors avoid cross-frame pass lifetime risk | `DESIGN`, lowest-risk first cache |
| Stationary local static-depth composition is feasible | `DESIGN`, resource binding proof pending |
| Arbitrary directional depth reuse is safe | `DISPUTE` |

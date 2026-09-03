# Fallout 4 VR Shadow Atlas and Clear Cost

**Status:** resource dimensions, focus usage, and full-subresource clear scope
confirmed; physical GPU bandwidth and time remain unmeasured

## Captured resource

Existing GPFIX focus-shadow capture identifies the exact depth resource used
by the fixed focus-shadow binding path:

- width `8192`;
- height `8192`;
- array size `4`;
- one mip;
- `R16_TYPELESS` texture;
- `D16_UNORM` depth view;
- depth-stencil and shader-resource bind flags;
- depth view exposes one array slice at a time.

The allocation size for the base texture is:

```text
8192 * 8192 * 4 slices * 2 bytes = 536,870,912 bytes = 512 MiB
```

This is a large atlas/array resource. The memory footprint is verified from
captured descriptors. It does not prove that every draw touches all pixels.
Entry viewports and scissors can use smaller regions.

## Confirmed full-subresource clear path

Flat PDB symbols identify the common renderer chain, and the FO4VR executable
independently contains the same control contract:

```text
BSShadowLight::RenderShadowMap                      flat 0x1428C9800
FO4VR common shadow-map renderer                    VR   0x142931940
  -> SetCurrentDepthStencilTarget(target, mode=0, slice, ...)
  -> SetCurrentViewportForceToRenderTargetDimensions
  -> Renderer::Flush
  -> target-state flush
  -> device clear DSV(flags=depth|stencil, clearDepth, stencil=0)
  -> device bind render targets and selected DSV
```

In FO4VR, `0x142931940` calls depth-target setter `0x141DB9E40` with mode `0`
and the shadow entry's slice index. Renderer flush `0x141D8DC70` reaches
`0x141D9B190`. That function maps mode `0` or `5` to clear flags `3`, resolves
the DSV for the selected target and slice, and calls the renderer-device method
at virtual offset `+0x1A8` before binding the DSV.

The flat executable independently shows the same state machine in
`0x141D16920`. Exact PDB symbols identify the upstream calls as
`SetCurrentDepthStencilTarget`,
`SetCurrentViewportForceToRenderTargetDimensions`, and `Renderer::Flush`.

A D3D11 depth-stencil clear applies to the complete DSV subresource. Viewport
and scissor do not restrict it. Therefore each entry passed to the immediate
common shadow-map renderer clears one complete selected array slice. The
normal queued frustum/parabolic path reaches the same complete-slice result
through setup callable `0x142932720`, which binds target mode `1` before its
single map task.

For the captured focus DSV, one logical clear covers
`8192 * 8192 * 2 = 128 MiB` of D16 depth. Four rendered focus entries can
therefore clear four such logical slices, or 512 MiB of subresource area, in
one frame.

This arithmetic is not a claim of 512 MiB of physical DRAM writes. Drivers can
represent a hardware clear with compressed metadata and materialize or
decompress it later. GPU timing and hardware counters remain required.

## Exact target ownership

Flat PDB symbol `BSGraphics::RenderTargetManager::QShadowMapArrayDepthStencil`
is `0x141D31770` and returns depth target ID `6`. Its FO4VR counterpart at
`0x141DB9CF0` returns ID `7`.

FO4VR frustum constructor `0x1429120E0` stores this returned ID at shadow-entry
offset `+0x60`. Parabolic constructor `0x142915210` stores the same ID for its
first entry and, when two-sided, for the second entry at `+0x170`; their slice
indices are `0` and `1` at entry offset `+0x6C`.

Directional constructor `0x14290CC30` instead assigns three VR depth-target
IDs to every `0x110` entry:

- entry `+0x60`: ID `0xE`, composite destination;
- entry `+0x64`: ID `0xF`, completed primary temporal source;
- entry `+0x68`: ID `0x10`, in-progress primary temporal target;
- entry `+0x6C`: cascade array-slice index.

Initializer `0x1428A4A60` creates IDs `0xE`, `0xF`, and `0x10` with the same
shadow resolution and array descriptor in VR mode. Queued setup
`0x142932720` clears `0x10` only at the start of the primary update interval,
then binds it without a clear for incremental primary work. At the rotation
boundary `0x1429327C0` swaps `0xF` and `0x10`, copies the completed `0xF` slice
to composite `0xE`, and binds `0xE` for the secondary partition.

The queued directional path therefore has a different bandwidth pattern from
frustum/parabolic maps: one scheduled full-slice clear of the in-progress map,
plus a complete `0xF -> 0xE` depth copy for each rendered directional entry,
plus secondary depth rendering into `0xE`.

### Current configured directional-copy scale

The authoritative selected MO2 profile is `Test`. Its active
`D:\FO4\profiles\Test\fallout4prefs.ini` currently contains:

```text
iShadowMapResolution=8192
```

Initializer `0x1428A4A60` creates directional targets `0xE`, `0xF`, and
`0x10` from the shadow-resolution global. At D16, one complete same-slice copy
has this logical source-plus-destination area:

```text
2 * 8192 * 8192 * 2 bytes = 268,435,456 bytes = 256 MiB
```

If four directional entries are queued, the four `0xF -> 0xE` copies represent
1 GiB of logical copy area per frame. At 90 frames per second this is 90 GiB/s
of logical source-plus-destination area before clear, raster, sampling, or
other rendering work.

This is a configured-cost bound, not a measured hardware-bandwidth result.
Runtime descriptors must confirm the live directional resources, and GPU
timestamps must account for driver fast paths and depth compression.

`BSImagespaceShaderCopyShadowMapToArray` remains present in VR. Its render
method is `0x1427DA730`. It independently asks for array depth target ID `7`,
binds the requested slice with mode `5`, and therefore also requests a full
depth-plus-stencil clear before its copy draw. Static analysis proves the
clear if this shader executes, but not which shadow families execute it in the
current VR frame. Runtime shader/draw capture must establish that frequency.

The recovered normal imagespace range dispatcher does not reach this effect.
`0x14284E370` dispatches only effect ranges `0x00..0x0E` and `0x10..0x16`;
wrapper `0x1427AFFE0` dispatches only `0x00..0x16`. The recovered single-effect
call sites for `0x1427B0010` and `0x1427B0080` also never request effect
`0x4F`, which is the manager slot for `CopyShadowMapToArray`. Thus, the class
is constructed but is statically unreachable through every recovered direct
dispatcher. An unrecovered virtual manager consumer can still call it. A
pass-through runtime hit counter at `0x1427DA730` is the final reachability
test; class presence alone is not evidence of per-frame copy cost.

### Target 6 scratch map and target 7 array

Initializer `0x1428A4A60` creates two adjacent shadow resources from the same
shadow-resolution global:

- target ID `6`: array count `1`;
- target ID `7`: array count `0x143924818`, captured as four slices in the
  current runtime.

`BSImagespaceShaderCopyShadowMapToArray::vfunction2` at `0x1427DA730` makes
their relationship explicit:

1. bind target ID `6` as the source shader resource through `0x141DBA470`;
2. read destination slice from copy-parameter field `+0x88`, defaulting to
   zero when the parameter object is absent;
3. bind target ID `7` and that slice with depth mode `5`;
4. flush the target, which requests a complete DSV clear;
5. build and draw one imagespace copy pass through
   `0x142890300 -> 0x142891040`.

Thus, some shadow path renders or exposes a single scratch depth map in ID `6`
and publishes it into a selected ID `7` array slice. The destination slice is
owned by the copy parameter, not by the source shadow entry.

The exact runtime family is still unresolved. Ordinary frustum entries store
ID `7`, slice `0`; two-sided parabolic entries store slices `0` and `1`;
directional entries use IDs `0xE/0xF/0x10`. Focus wrappers are all constructed
with entry slice `0`, while the coordinator owns separate per-focus-index
render descriptors. Static entry state alone therefore cannot identify the
final persistent focus-array slice.

The mode-5 clear may be redundant if the copy draw writes every depth pixel in
the selected slice with no discard. That is not yet proved. Accepting this
optimization requires the exact copy DXBC, viewport, primitive coverage,
depth-write state, and runtime execution count. A partial or discarded copy
requires the clear.

## Required capture

Hook the exact D3D11 clear boundary to measure the confirmed behavior without
changing output:

- resource identity, format, dimensions, and DSV slice;
- source target ID `6`, copy-parameter destination slice `+0x88`, and final
  target ID `7` identity;
- active viewport and scissor at the clear;
- shadow task/family and entry index;
- clear count per frame and per resource slice;
- depth copy source/destination IDs, slices, dimensions, and count;
- subsequent draw viewport rectangles;
- asynchronous GPU time around the complete clear/map family.

The hook must aggregate in memory. It must not log per clear in the render hot
path.

## Quality-preserving solutions if full clears are confirmed

### 1. Regional depth clear draw

Clear only the map's atlas rectangle with a depth-only fullscreen triangle or
quad constrained by viewport and scissor. Preserve the exact clear depth and
depth format. Restore all pipeline state or execute through a self-contained
renderer callable. This is useful only if runtime capture proves that the
following map occupies a strict sub-rectangle. The recovered stock call first
forces the viewport to target dimensions, so no sub-rectangle may be assumed.

### 2. Per-map pooled depth textures

Allocate right-sized pooled depth textures for focus/local maps, then publish
their SRVs through an indirection table. This reduces clear area but changes
the atlas contract and shader indexing. It has higher compatibility risk.

### 3. Atlas tile generation tracking

Track which atlas rectangles need clearing and skip only a clear whose target
rectangle will be completely overwritten by depth draws. This is rarely safe
for sparse geometry; uncovered pixels must retain the stock far-depth value.

### 4. Resource aliasing or sparse residency

D3D11 resource and driver constraints make this a later option. Do not replace
the verified atlas with sparse or aliased storage without a complete device,
view, copy, reset, and shader-access proof.

## Risks

- partial clear rectangle off-by-one leaves stale depth and false shadows;
- array-slice or atlas-index errors create eye/focus mismatch;
- a draw-based clear can cost more than hardware clear on some GPUs;
- pipeline-state save/restore can add CPU overhead;
- shrinking the resource without changing all consumers breaks coordinates;
- reducing resolution is a quality tradeoff and is not part of this design.

## Verdicts

| Claim | Verdict |
|---|---|
| Focus-shadow path uses an 8192x8192x4 R16 depth array | `CONFIRMED` runtime descriptor |
| The resource consumes 512 MiB | `CONFIRMED` descriptor arithmetic |
| Every immediate common-renderer entry clears its complete selected DSV slice | `CONFIRMED` static control path |
| Queued frustum/parabolic entries clear their complete selected DSV slice | `CONFIRMED` setup callable and mode-1 clear path |
| Four focus maps cause 512 MiB of physical memory writes | `INCONCLUSIVE`; logical area is 512 MiB, hardware fast-clear behavior is unmeasured |
| Frustum/parabolic entries use array depth target ID 7 | `CONFIRMED` constructors and query function |
| Directional `0xF` is completed primary, `0x10` is in-progress primary, and `0xE` is composite | `CONFIRMED` queued callable path |
| Directional queued composition performs a complete `0xF -> 0xE` slice copy | `CONFIRMED` wrapper and device-call contract |
| Directional IDs 0xF and 0x10 are redundant eye-map draws | `DISPUTE` |
| CopyShadowMapToArray requests another full slice clear when executed | `CONFIRMED` static shader render path; execution count pending |
| CopyShadowMapToArray publishes target 6 into a selected target-7 slice | `CONFIRMED` static binding path |
| The normal imagespace pipeline dispatches CopyShadowMapToArray | `DISPUTE`; all recovered range and direct dispatchers exclude effect `0x4F` |
| The copy draw fully overwrites every depth pixel | `INCONCLUSIVE`; DXBC and runtime viewport proof required |
| Entry `+0x6C` alone identifies persistent focus ownership | `DISPUTE` |
| Regional clear can preserve quality if rectangles are exact | `DESIGN`, GPU benchmark required |

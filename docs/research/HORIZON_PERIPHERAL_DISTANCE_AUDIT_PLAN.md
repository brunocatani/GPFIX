# FO4VR Peripheral Horizon Distance Audit Plan

**Date:** 2026-08-15  
**Target:** local `Fallout4VR.exe` through `ghidra_fo4vr`  
**Testbed:** `F:\fo4dev\PROJECT_ROCK_V2\secondary_projects\GPFIX`  
**External sources:** prohibited  
**Runtime observation:** while the player remains stationary, distant horizon content including mountains and ocean/water is less visible near the forward center of view and becomes more visible as head rotation carries it into the eye periphery.

**Audit outcome:** completed. The finite planar world-camera far plane is confirmed as the sufficient primary mechanism. The live GPU projection uses near approximately `1` and far approximately `50,000`; its asymmetric wide-FOV outer rays reach approximately `1.52x` farther radially at the horizontal edge and `1.93x` farther at the widest lower corner. Native CPU culling independently uses a six-plane frustum of the same planar shape, although its exact live combined-frustum far value remains to be captured before implementation. Exact stock water distance fog and generic fade-node distance are radial counterexamples, not the cause. Full evidence and the quality-preserving diagnostic are recorded in `HORIZON_PERIPHERAL_DISTANCE_RESEARCH.md`.

## Question

Which active FO4VR system makes effective horizon visibility increase toward peripheral rays: projection/far clipping, fog or shader fade using camera-forward depth, terrain/water LOD selection, CPU frustum/occlusion culling, or a VR compositor/projection mismatch?

## Blind protocol

Raw shader identities, native functions, setting strings, and camera fields are analyzed before attaching semantic labels. Each result records a counterpoint and receives `CONFIRMED`, `PARTIAL`, `DISPUTE`, or `INCONCLUSIVE`.

## Wave 1 — Projection and camera foundation — COMPLETE

- Recover the active per-eye projection/frustum fields and near/far construction.
- Determine whether far visibility is bounded by a planar camera-forward `z = far` plane, radial distance, or an infinite/reversed projection.
- Verify every camera/frustum offset with at least two independent accesses before assigning semantics.
- Compare VR and flat construction only after the VR path is established.

Success criterion: an exact mathematical statement of the radial reach of center and peripheral rays, tied to verified live producer data.

## Wave 2 — Distant geometry admission — COMPLETE FOR ROOT-CAUSE ISOLATION

- Trace landscape LOD, distant-object/tree, water, and general scene culling consumers.
- Classify distance tests as Euclidean/radial, squared radial, camera-forward/view depth, projected size, or frustum-plane only.
- Distinguish draw admission from pixel opacity/fog.

Success criterion: identify which system can make already distant geometry appear at the periphery without player translation.

## Wave 3 — Pixel-stage horizon visibility — COMPLETE FOR WATER/LANDSCAPE COUNTERCHECK

- Inventory landscape LOD, distant-object, water/ocean, fog, sky, and atmosphere shader contracts from the local shader corpus/runtime catalog.
- Trace reconstructed position/depth used for fog/fade.
- Test whether consumers use `length(viewPosition)` or camera-forward `viewPosition.z`.

Success criterion: prove or reject view-depth-driven peripheral defogging/fade independently of CPU culling.

## Wave 4 — Counterpoints — COMPLETE

- Occlusion-query/HZB latency or conservative expansion.
- Stereo combined-frustum versus per-eye frustum mismatch.
- Hidden-area mask, lens warp, or compositor-visible FOV mismatch.
- TAA/history reveal, weather-specific fog, and water-plane limits.
- Intentional LOD projected-size behavior rather than a defective visibility boundary.

Success criterion: record why each alternative does or does not fit mountains and ocean changing together with head rotation.

## Output

- `HORIZON_PERIPHERAL_DISTANCE_RESEARCH.md` — evidence, verdicts, equations, unknowns, and the smallest safe GPFIX diagnostic.
- No production fix until the responsible layer is isolated and a quality-preserving correction is specified.

The responsible layer is now isolated. The synchronized CPU-plus-GPU far-plane
A/B was subsequently authorized and implemented in GPFIX at the complete
world-camera producer `0x142804A90`; it raises only the verified main-world
stock far argument from approximately 50k to 100k before the engine rebuilds
both eye frusta and the combined CPU culling frustum. A GPU-only matrix edit
remains explicitly excluded because it would conflict with native CPU culling.

# FO4VR AO And Pitch-Dependent Visual Research

**Started:** 2026-08-14  
**Testbed:** GPFIX at `ecf3624207291adfcb539a045546f5f11dfa2c5e`  
**Binary authority:** local FO4VR image exposed by `ghidra_fo4vr`  
**External web sources:** prohibited for this investigation

## Objectives

1. Classify the vanilla FO4VR SAO implementation from shader math and native ownership, rather than from the `SAO` name.
2. Determine whether a dormant HBAO path exists and can be enabled, or whether true HBAO requires a replacement implementation.
3. Distinguish ordinary directional-shadow behavior from screen-space AO/reflection movement before changing the shadow pipeline.
4. Identify and correct the corresponding in-screen pitch-dependent behavior in SSLR and related screen-space effects.
5. Prove every candidate independently in GPFIX before proposing promotion into Community Shaders.

## Blind-verification waves

| Wave | Priority | Evidence | Success criterion | Output |
|---|---:|---|---|---|
| AO classification | High | Exact raw/blur shader instructions, resources, constants, native pass ownership | Algorithm family and limitations proven from math; alternative interpretation addressed | `AO_ALGORITHM_AND_HBAO.md` |
| Directional-shadow pitch | Closed for current symptom | Exact shadow producer/composite shaders, camera/cascade constants, native update path | Headset observation isolates stable cast shadows from changing screen-space effects | `PITCH_DEPENDENT_SHADOWS.md` |
| Screen-space pitch | Critical | SSLR prepass/raytrace/blur/composite instructions and constant producers | In-screen defect isolated from unavoidable off-screen data loss | `PITCH_DEPENDENT_SCREEN_SPACE_EFFECTS.md` |

## Evidence rules

- Record exact shader byte length, DXBC checksum, stable hash, stage, and resource/constant contract before patching.
- Record exact FO4VR RVA, live signature/prologue, callers, state reads, and state writes for every native hook proposal.
- Include a counterpoint for each interpretation and mark conclusions `CONFIRMED`, `PARTIAL`, `DISPUTE`, or `INCONCLUSIVE`.
- Keep observation, inference, and runtime proof separate.
- Reject broad shader interception, descriptor-only matching, frame-order assumptions, and silent fallbacks.
- Preserve image quality. Any quality/performance tradeoff requires explicit user approval.

## Experiment order

1. Static shader/native reconstruction.
2. Read-only runtime telemetry sufficient to distinguish competing causes.
3. One-variable diagnostic replacement or constant override.
4. Headset A/B at the same location, weather, time, stance, and pitch path.
5. Remove disproved instrumentation and retain only exact-identity production logic.
6. Build-enforced regression, capped Release build, deployment, runtime confirmation, commit, and post-commit regression.

## Current status

- GPFIX working tree was clean at investigation start at commit `ecf3624207291adfcb539a045546f5f11dfa2c5e`.
- `ghidra_fo4vr` preflight passed using independently established function `0x1429126C0`.
- AO classification is complete: active FO4VR AO is compute Scalable Ambient Obscurance in the SSAO family, not HBAO. Flat Fallout 4's NVIDIA GFSDK HBAO+ host path is absent from FO4VR.
- The directional-light investigation found real VR-only cutoff/radial mechanisms, but headset isolation now reports ordinary cast shadows stable while AO/reflections change. The prior active cutoff A/B therefore did not measure a shadow-only symptom. All GPFIX directional-shadow patch/capture code is removed and stock shadow bytecode is restored. The exact shader/capture/replay evidence remains documented for a future independently reproduced shadow defect.
- Removing the SAO eye-local position bias, independently disabling 99% temporal history, and removing the `dispatchThreadId.x/y` spiral hash each produced no headset change; all three were restored. World-tangent footprints using residual `PS b12` and then the exact camera passed to SAO vfunction10 at `0x1428863D0` were both more head-coupled than baseline and were completely removed. Existing-history world reprojection was proven active by its exact hook, camera capture, private `b1`, and 8,820-byte shader, but headset AO remained materially worse than the stereo-correct baseline. It was also completely removed.
- SSLR has three independently proven pitch/periphery mechanisms: a view-space `reflected.z > 0.2` hard gate, a projected-endpoint singularity near the view plane, and a fixed 0.5 eye-local UV ray-length fade.
- Markdown evidence ledgers are intentionally uncommitted under the workspace rule. Directional-shadow diagnostics were removed in `f5422b8`; unchanged position and temporal A/Bs `19c41ac`/`46cf8db`, spatial-seed A/B `f5142ad`, three world-footprint candidates, and existing-history reprojection `94c68b1` are all superseded. The current built/deployed DLL SHA-256 is `7A8A6AA28FF426DA4F8A3082DC0F757D5165C6A656DD636CB52CF92BD4473A61`.

## Next isolated runtime order

1. Keep the proven stereo-correct SAO baseline active; no experimental AO hook or private buffer remains.
2. Before another AO implementation, choose explicitly between a higher-fetch rotationally symmetric estimator and a dedicated world-position cache. Both change architecture or GPU cost.
3. Prototype `HorizonAOExperimental` only as a distinct optional algorithm, preserving corrected SAO as the known-good fallback.

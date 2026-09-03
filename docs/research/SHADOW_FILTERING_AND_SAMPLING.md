# FO4VR Shadow Filtering and Sampling

**Status:** exact active directional and focus consumers audited; setting to
feature-bit mapping confirmed; feature-bit to every DXBC permutation pending  
**Goal:** reduce GPU shadow-sampling cost without lowering filter quality, and
identify where measured CPU headroom can increase quality

## Active directional consumer

The executing ordinary directional-light pixel shader is:

```text
F:\fo4dev\PROJECT_ROCK_V2\.tmp_gpfix_fxp_extract\
shader_3089_PS_0x00a2694c.dxbc
```

- size: `9,388` bytes;
- SHA-256:
  `E3CFEE84B3481A153FAD02FA5F65C359684C862396DDE526C9FAA07A13D303B2`;
- model: `ps_5_0`;
- inputs: `SV_POSITION`, `EYEINDEX`;
- shadow resource: comparison-sampled `Texture2DArray t5`, sampler `s5`;
- captured viewport: `5376 x 2880`;
- captured map: `8192 x 8192`, two active directional array layers.

The shader implements one 3-by-3 PCF kernel as nested loops. The inner
instruction is `sample_c_lz_indexable`; the loops execute it nine times and
average with `1/9`.

In the cascade-overlap branch it evaluates a second 3-by-3 kernel, so an
overlap pixel performs eighteen comparison samples before blending. Outside
the overlap it performs nine.

The captured stereo viewport has `15,482,880` pixels. If a draw covers the
complete viewport, one nine-sample evaluation represents `139,345,920`
comparison-sample instructions; eighteen represents `278,691,840`. These are
upper bounds per complete-viewport draw, not measured texture transactions or
proof that every pixel reaches the sample block.

## Active shadow-only directional consumer

The executing shadow-only consumer is:

```text
F:\fo4dev\PROJECT_ROCK_V2\.tmp_gpfix_fxp_extract\
shader_3008_PS_0x008f4408.dxbc
```

- size: `3,248` bytes;
- SHA-256:
  `01F79A515E3DD40DE31B56EE49E2FCEE079FC97D9550C8E28A17EFD2139BC1D0`;
- shadow resource: comparison-sampled `Texture2DArray t5`, sampler `s5`;
- filter: one nested 3-by-3 loop, nine comparison samples.

It does not contain the ordinary consumer's second cascade-overlap kernel.
Runtime census previously showed both exact consumers executing. Their exact
screen coverage and whether their shadow factors can share one precomputed
result require the Phase 0 draw capture.

## Exact focus-shadow consumer

Both focus DFLight aliases are byte-identical:

```text
shader_3019_PS_0x0091bd10.dxbc
shader_3156_PS_0x00b56030.dxbc
```

- size: `19,504` bytes;
- FNV-1a 64: `F4EBA56324D74051`;
- DXBC checksum words:
  `6C19C7D4 FF8FE5A6 94E7B9E2 C02418F2`;
- SHA-256:
  `7B4D96006D60D5BF66FB0599D40EEA99B713C25B1B89329C9DE6CCBB4FB36322`;
- inputs: `SV_POSITION`, `EYEINDEX`;
- outputs: two MRT targets;
- shadow resource: comparison-sampled `Texture2DArray t5`, sampler `s5`.

This shader does not use the directional 3-by-3 box. It loops eight times and
per iteration issues two comparison samples from an immediate Poisson-style
offset table. It therefore performs sixteen hardware PCF samples and averages
with `1/16`. Its sample radius is based on `3 * CB2[37].z`.

The sixteen locations are distributed rather than one contiguous grid. A
directional gather optimization cannot be copied to this consumer without
changing its kernel.

## Setting boundary

`uiOrthoShadowFilter:Display` is cached at shadow renderer state offset
`+0x190`. The recovered engine range is `0..5`. The local Community Shaders
runtime writes both the INI setting and this cached field because changing only
the INI value after startup does not update the live renderer state.

The setting conversion function has now been recovered independently in both
binaries:

- flat `BSDFLightShaderCommonFeatures::ConvertFilterSettingToFeature`:
  `0x1428DB980`;
- FO4VR equivalent: `0x14292F270`.

Both functions are identical:

```text
value 0 -> no filter feature bit
value 1 -> bit 19, 0x00080000
value 2 -> bit 20, 0x00100000
value 3 -> bit 21, 0x00200000
value 4 -> bit 22, 0x00400000
value 5 -> bit 23, 0x00800000
```

FO4VR frame coordinator `0x142846D60` reads the cached orthographic setting
from renderer state `+0x190`, calls `0x14292F270`, and ORs the resulting bit
into the DFLight technique key. It does this in both ordinary directional and
shadow-only setup paths. This confirms that the values are technique features,
not direct PCF radius or sample-count integers.

Flat `BSDFLightShader` constructor clamps `uiOrthoShadowFilter` to `5` and
`uiShadowFilter` to `3`. The local/general setting uses the same conversion
helper in local-light draw setup. Therefore the local engine range selects no
feature or bits `19..21`; the orthographic range can also select bits `22` and
`23`.

The remaining mapping is narrower: determine which exact DXBC shader and
sample kernel the technique system resolves for each feature bit. Current
active-consumer sample counts are authoritative for the captured runtime state;
they must not be generalized to all six settings.

The Phase 0 capture should record, for values `0..5` in one unchanged scene:

- requested value and resulting feature bit;
- exact pixel-shader checksum and byte count;
- comparison-sample instruction count and loop bounds;
- directional ordinary, directional shadow-only, local, and focus families;
- visual output hashes before restoring the production value.

This does not require guessing from FXP sentinel metadata. The current
extractor's mask/value annotations are useful candidates but are not a proved
replica of the engine's complete technique resolver.

## Quality-neutral directional optimization

### Gather reconstruction candidate

The nine adjacent `SampleCmp` positions read one regular texel grid through a
comparison sampler. A replacement can potentially use comparison gathers to
fetch the required raw comparison neighborhood and reconstruct the exact
bilinear PCF weights in arithmetic.

The target is:

- four comparison gathers for one reconstructed 4-by-4 neighborhood instead
  of nine comparison samples;
- eight gathers in the cascade-overlap case instead of eighteen samples;
- identical comparison function, texel-center convention, fractional weights,
  array layer, address mode, and border behavior;
- no temporal approximation.

This is a design, not yet a proven replacement. DXBC/HLSL validation must
confirm `Texture2DArray` comparison-gather support for the installed D3D11
feature level and reproduce stock edge behavior. CPU replay must compare every
fractional texel phase and depth value, followed by GPU texture equality.

If exact reconstruction is impossible, retain the stock kernel. A merely
similar blur is not accepted.

### Loop unrolling

The stock compiler retains dynamic loop instructions for the fixed three-step
loops and the fixed eight-step focus loop. Exact unrolling can remove integer
loop/control overhead without changing samples. The gain may be small on the
4090 and can increase shader size. Benchmark it separately from sample-count
changes.

## Shared screen-space shadow factor candidate

If runtime capture proves that several full-screen consumers reconstruct the
same directional receiver and repeat the same PCF result, compute the exact
per-eye directional shadow factor once into a full-resolution mask and let
later consumers sample it.

Requirements:

- same scene-depth version and per-eye reconstruction;
- same cascade selection, overlap blend, cutoff, radial confidence, and map
  generation;
- enough mask channels to preserve any factor that differs between consumers;
- execution before every dependent consumer and after the final map update;
- no cross-eye reuse;
- no resolution reduction or temporal reprojection in the first version.

This trades repeated comparison sampling for one compute/filter pass plus
ordinary mask reads and mask bandwidth. It is valuable only if multiple
consumers cover enough of the same pixels. The profiler must measure this.

## Local/focus filtering policy

Preserve the sixteen-position focus Poisson kernel initially. Randomly
subsampling it across frames and accumulating temporally can lower per-frame
cost, but in VR it risks shimmer, ghosting, and eye disagreement. It is not a
quality-neutral first optimization.

The more promising local-light optimization is tiled lighting: avoid executing
the sixteen-sample shader for pixels outside the light's affected tiles. This
reduces evaluated pixels without changing the filter at pixels that remain.

## Quality improvements after performance recovery

Measured CPU/GPU headroom can support optional improvements:

- more stable or wider PCF with exact per-eye coordinates;
- receiver-plane or normal-aware bias after acne/peter-panning validation;
- contact shadows for near-field detail, as a complement rather than a shadow
  map replacement;
- blocker-aware penumbra only with stable stereo sampling and no light leaking;
- higher local-light filter quality inside tiled light coverage.

Do not combine these quality changes with the initial equivalence-oriented
performance patches. Each needs an independent A/B and GPU budget.

## Required profiler fields

- exact pixel shader identity and filter setting;
- draw viewport/scissor and covered pixel count estimate;
- comparison-sample instruction count per executing path;
- cascade-overlap pixel ratio;
- early-out ratio before the filter block;
- directional, shadow-only, focus, and local consumer GPU times;
- texture cache and sampler utilization where available;
- repeated consumers using the same map/depth/constants generation;
- full-resolution mask write/read bandwidth for the shared-factor candidate.

## Verdicts

| Claim | Verdict |
|---|---|
| Active ordinary directional filter uses nine SampleCmp operations | `CONFIRMED` |
| Cascade-overlap pixels can use eighteen SampleCmp operations | `CONFIRMED` |
| Active shadow-only consumer uses nine SampleCmp operations | `CONFIRMED` |
| Exact focus consumer uses sixteen Poisson-position SampleCmp operations | `CONFIRMED` |
| All shadow filters use the same 3-by-3 kernel | `DISPUTE` |
| Orthographic values 0..5 map to none or feature bits 19..23 | `CONFIRMED` in flat and VR |
| Local values 0..3 map to none or feature bits 19..21 | `CONFIRMED` range and shared converter |
| Every feature bit's exact DXBC/sample kernel is known | `INCONCLUSIVE`; runtime identity sweep pending |
| Directional comparison-gather reconstruction can preserve exact output | `DESIGN`, proof pending |
| Temporal focus-kernel subsampling is quality-neutral in VR | `DISPUTE` |
| Tiled lighting can reduce local filtered pixels without lowering kernel quality | `DESIGN`, runtime cost pending |

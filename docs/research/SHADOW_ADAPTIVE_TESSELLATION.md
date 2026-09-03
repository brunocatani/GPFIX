# Fallout 4 VR Adaptive Tessellation for Shadow Performance

**Status:** shader census started; active shadow-stage use is not yet proven

## Scope

Adaptive tessellation can reduce generated GPU primitives and hull/domain
shader work. It does not directly remove CPU draw calls. It is therefore a
secondary optimization beside CPU accumulation, occlusion, batching, and map
reuse.

## Verified local evidence

The local stock shader extraction contains:

- 69 hull-shader (`HS`) blobs;
- 69 domain-shader (`DS`) blobs;
- material/property names `bTessellate` and `Tessellate`;
- shader macros `TESSELLATE_DISP_HEIGHT` and
  `TESSELLATE_DISP_NORMALS`;
- setting `fTessFactorMaxDistanceScale:Display`;
- a shader variable named `tesselationFactor`.

The active `Test` profile sets
`fTessFactorMaxDistanceScale=100.0000`. The exact hull constant writer and
meaning of that scale remain to be recovered before it is changed.

This proves that FO4VR ships a real D3D11 tessellation path. It does not prove
how many shadow draws bind hull/domain shaders. The next runtime census must
record HS/DS identity and patch/triangle counts only while a verified shadow
target is active.

### Hull-shader behavior census

All 69 local stock HS blobs were disassembled with the local Windows SDK
compiler. They use triangle patches, fractional-odd partitioning, clockwise
triangle output, and declare a maximum tessellation factor of `16`.

Two factor families exist:

| Family | Count | Factor behavior |
|---|---:|---|
| Fixed | 29 | all three edge factors and the inside factor are hard-coded to `4.0` |
| Uniform constant | 40 | one value from eye-indexed `CB2[eye].w`, or `1.0` for the fallback condition, is clamped to `16` and copied to every edge and the inside factor |

The dynamic family is not patch-adaptive. It uses one uniform value for the
whole triangle and does not calculate projected edge length, curvature, or
shadow-texel error inside the hull shader. The fixed family always generates
factor-four tessellation when active.

### Exact dynamic hull input

Representative dynamic hull shader
`shader_2368_HS_0x0067c21c.dxbc` confirms the factor source and condition:

- constant buffer `CB2` contains eight `float4` registers;
- the patch carries an `EYEINDEX` input;
- `CB2[eye + 0].w` is the tessellation factor;
- `CB2[eye + 6].xyz` supplies an eye-indexed position used by the control-point
  path;
- the factor is used only when at least one control point has the marked
  `TEXCOORD7.z < 0` condition;
- otherwise the factor is `1.0`;
- the selected factor is clamped to `16.0`;
- the same value is copied to all three edge factors and the inside factor.

Thus the active dynamic path can vary by eye, but not by edge or projected
patch error. A triangle receives uniform subdivision even when one projected
edge is much shorter than another.

Representative fixed shader `shader_2365_HS_0x0067aed4.dxbc` has no constant
buffer and writes `4.0` to every edge and inside factor.

### Exact hull-stage binding boundary

D3D initialization at `0x141D9BC60` proves the immediate context identity.
The relevant D3D11 vtable methods are:

- `+0x1E0`: `HSSetShader`;
- `+0x1F0`: `HSSetConstantBuffers`.

Correction: the earlier `+0x1A8/+0x1B8` labels were wrong. The authoritative
Windows SDK `ID3D11DeviceContext` vtable places `ClearDepthStencilView` at
`+0x1A8`, `ExecuteCommandList` at `+0x1D0`, `HSSetShader` at `+0x1E0`, and
`HSSetConstantBuffers` at `+0x1F0`.

Renderer shader-stage binding helper `0x141D92C00` calls `HSSetShader` at
`+0x1E0` when its cached hull-shader owner changes. Hull constant-buffer
range flush `0x141DA8020` calls `HSSetConstantBuffers` at `+0x1F0`.
A shadow-scoped hook at the API methods can therefore prove active HS identity
without inferring it from technique metadata.

`0x141D9B190` is not a hull-stage binding function. It owns render-target
flush and calls `ClearDepthStencilView` at `+0x1A8`. Its previous hull-stage
label resulted from the incorrect vtable offset map and is withdrawn.

When a dynamic hull shader is observed, track the buffer bound to hull slot 2
and capture the latest engine-written `CB2[eye].w` values. Do not map a bound
dynamic buffer synchronously from the profiler. Observe the engine's existing
buffer update or Map/Unmap lifetime and copy the bounded values outside the
hot path.

An A/B with deliberately different `fTessFactorMaxDistanceScale` values can
then establish whether that setting controls `CB2[eye].w`. Static string
placement alone does not prove the field mapping.

Representative metadata associates these permutations with the
`MultiLayerParallax` technique flag. This makes tessellation relevant to
displaced/parallax materials, but active use in shadow caster passes remains a
runtime question.

### Shadow-technique compatibility census

The local technique interpretation associates bit `0x200` with a
shadow/depth subfamily. Every one of the 69 stock HS metadata records:

- includes `0x200` in its technique mask;
- requires the corresponding value bit to be `0`.

No extracted BSLighting hull shader accepts a technique with `0x200` set.
However, the verified BSLighting shadow-pass generator at `0x1427A3250` does
not set this bit for every returned shadow pass:

- one special branch always ORs `0x200` into its type-7 pass;
- the main lighting pass starts from `0x2002` or `0x1A`, neither of which
  contains bit `0x200`, and adds `0x200` only for a particular property flag;
- an auxiliary material pass starts from `0x204` and therefore excludes the
  recovered hull permutations;
- geometry-only auxiliary passes can use technique zero, but also lack the
  recovered hull permutations' required multilayer-parallax flag.

Thus `0x200` partitions shadow-pass subfamilies; it is not a universal marker
present on every pass returned in the shadow-oriented accumulator modes.

The current static verdict is therefore:

- BSLighting tessellation exists for ordinary material rendering;
- the recovered HS permutations cannot execute for shadow passes that set
  `0x200`;
- other primary passes returned by the same shadow generator can leave
  `0x200` clear, so static metadata alone cannot exclude shadow tessellation.

This is `INCONCLUSIVE` for total shadow-stage use. Active D3D11 stage binding
must be captured during verified shadow draws and separated by pass family.

The local F4SEVR material layout exposes the engine-side inputs:

- `Tessellate`;
- `bCastShadows` and `bReceiveShadows`;
- `bNonOccluder`;
- `bMultiLayerParallax`;
- displacement bias and scale;
- `fTessellationPNScale`;
- `fTessellationFadeDistance`;
- `fTessellationBaseFactor`;
- dominant-UV and crack-free-normal requirements.

This supports the interpretation that the 40 uniform-factor hull shaders
receive a CPU/material-selected factor. The hull shader then applies the same
factor to every patch edge instead of adapting it to projected patch error.

## No-quality-loss adaptive metric

Camera distance alone is not the correct shadow metric. Tessellation for a
shadow caster should follow projected error in the shadow map:

- project each patch edge into the active cascade or local shadow map;
- estimate displacement/silhouette error in shadow texels;
- select the lowest crack-compatible factor whose maximum error remains below
  a fixed sub-texel threshold;
- use the maximum requirement across every cascade/eye output that consumes the
  patch;
- quantize shared-edge factors consistently to prevent cracks.

Generating multiple triangles inside one shadow texel cannot increase stored
shadow-map detail unless displacement changes the winning depth or silhouette.
Those sub-texel triangles are candidates for reduction with no visible loss.

## Stereo main-view metric

For tessellated geometry rendered to the headset, evaluate projected error for
both eyes and use the maximum. Preserve near-field silhouette and displacement
detail while reducing far/subpixel tessellation. A single-eye or center-eye
factor can produce stereo edge mismatch.

## Quality-preserving redistribution

Adaptive factors can improve quality at the same or lower GPU cost:

- spend more tessellation where displacement curvature or silhouette error is
  visible;
- spend less on flat, distant, back-facing, occluded, or sub-texel patches;
- use shadow-map texel density for caster passes and stereo pixel density for
  visible passes;
- apply temporal hysteresis and quantization so factors do not shimmer with
  HMD motion.

## Required shader and runtime map

- identify all 69 HS/DS pairs and their material permutations;
- identify which shadow techniques bind them;
- recover hull constant-buffer fields, partitioning mode, output topology, and
  patch control-point count;
- map `fTessFactorMaxDistanceScale` to the exact hull constant writer;
- capture `HSSetShader`, hull slot-2 buffer identity, and both
  `CB2[eye].w` values;
- count input patches and generated primitives per shadow family;
- identify displacement texture and material flags required for depth-correct
  shadows;
- verify alpha-tested and dismemberment permutations separately.

## Risks

- reducing tessellation can change displaced silhouettes and shadow depth;
- independent patch factors can crack;
- HMD-relative factors can shimmer or differ between eyes;
- a factor suitable for the camera can be insufficient for a high-resolution
  near shadow cascade;
- changing tessellation does not solve CPU submission when every object remains
  a separate draw;
- the RTX 4090 can make tessellation a small fraction of the current frame while
  the CPU remains dominant.

## Acceptance

The first A/B must preserve draw identities, shadow distance, resolution,
filtering, and caster coverage. It changes only hull factors. Capture:

- input patches and generated primitives;
- HS/DS and shadow-family GPU time;
- per-cascade depth-image difference;
- final stereo shadow-image difference;
- crack, silhouette, displacement, and temporal-shimmer tests;
- GPU and full-frame time with the CPU submission count unchanged.

Adaptive tessellation becomes a priority only if the runtime census shows
material tessellation contributes significant shadow or main-view GPU time.

If runtime capture confirms no HS/DS during shadow-map generation, adaptive
tessellation remains useful for main-view GPU performance and quality, but it
does not reduce shadow draw calls or the CPU shadow bottleneck. A future
quality feature could add displacement-correct tessellated caster depth, but
that would increase shadow GPU work and must be treated separately from the
performance overhaul.

## Current implementation consequence

Do not implement adaptive shadow tessellation before the HS binding census.
Static evidence excludes tessellation only from the `0x200` shadow-pass
subfamilies. It does not exclude it from every primary pass returned by the
shadow generator.

Adaptive tessellation remains a credible main-view RTX 4090 optimization. The
replacement factor should use projected edge/error information already
available through the per-eye patch inputs and select the maximum requirement
across both eyes. It must preserve the stock marked-patch condition, fractional
odd partitioning, factor-16 cap, PN/displacement semantics, and crack-compatible
shared edges.

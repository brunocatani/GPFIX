# Fallout 4 VR Tiled Deferred Lighting and Shadows

**Status:** five VR gates verified; performance and stereo correctness require
runtime GPU capture

## Scope

Tiled deferred lighting does not generate shadow maps. It changes the later
lighting stage that selects lights and samples their shadow data for screen
pixels. It can therefore improve scenes with many overlapping local lights,
but it does not remove caster traversal, shadow pass construction, or shadow
depth draws.

## Verified dormant path

FO4VR function `0x142889A80` constructs a renderer object named
`DFTiledLighting`. When control byte `0x143924AF8` is active, it:

- computes tile dimensions as `ceil(width / 8)` and `ceil(height / 8)`;
- creates four GPU buffers;
- sizes two buffers by tile count;
- clears an 80,000-byte CPU-side region;
- initializes the tiled frame index and dimensions.

The main renderer coordinator uses state byte `0x146885CD6` to decide whether
to execute tiled-lighting preparation. Setter `0x14284F270` writes that byte.

The compiled tiled control at RVA `0x3924AF8` is `1` in the current executable,
so dimension and resource-allocation branches are normally eligible. The
separate renderer-VR branch still prevents enabling execution state
`0x146885CD6`. The implementation can therefore exist and allocate support
resources while remaining inactive in VR.

At the end of `0x1427EE2F0`, the engine tests renderer-context byte
`[0x146239340 + 4]` through `0x141D947D0`. When that byte is nonzero, the stock
branch skips `0x14284F270(1)`. Other recovered renderer code uses this byte to
select VR-specific behavior. This is the direct VR disable gate.

## Local Community Shaders reference

The allowed local Community Shaders port removes five gates:

| RVA | Verified stock behavior |
|---:|---|
| `0x02889ACF` | skip 8x8 dimension initialization when tiled control is off |
| `0x02889B62` | skip tiled structured-buffer allocation when control is off |
| `0x028A5A86` | skip resource definitions `0x6C/0x6D` when control is off |
| `0x028A5BCC` | skip resource definitions `0x26/0x27` when control is off |
| `0x027EE5CC` | skip enabling tiled execution when renderer VR byte is set |

The port also forces its tiled setting and validates the exact FO4VR 1.2.72
instruction signatures. These patches are useful reference evidence, not a
complete performance proof.

## Expected cost movement

The tiled path bins screen-space work into 8x8 groups and uses per-tile GPU
buffers. Its intended saving is to avoid evaluating every local light and
shadow sampler for pixels outside that light's affected tiles.

It can move cost in both directions:

- lower deferred-lighting pixel work when many lights overlap the view;
- extra tile-list construction, compute dispatch, buffers, barriers, and
  memory traffic;
- no reduction in shadow-map generation cost;
- possible higher fixed overhead in scenes with few lights.

No FPS gain is claimed without asynchronous GPU timestamps and light-count
measurements.

## Quality and safety requirements

- both eyes must receive correct tile dimensions, projection constants, and
  light lists;
- packed VR render-target dimensions and per-eye boundaries must not allow a
  light to leak between eye regions;
- directional, focus, frustum, and parabolic shadow indices must match the
  non-tiled path;
- alpha, fog, image-space, and transparent lighting paths must remain
  unchanged where tiled lighting is not their owner;
- resize, device reset, headset resolution change, and world reload must
  rebuild all four buffers;
- the path must fail closed to stock deferred lighting if any required
  resource or shader contract is absent.

## Relationship to four cascades

The same local feature also extends directional shadows to four cascades and
forces all four cascade masks active every frame. That is a quality feature
with increased traversal, map generation, bandwidth, and sampling cost. It is
not part of the tiled-lighting performance claim and must be measured
separately.

An optimized four-cascade mode should first implement fused traversal,
selective exact reuse, and modern worker decomposition. It must not hide the
extra cost behind the tiled-lighting gain.

The verified stock mask table is `0x3, 0x5, 0x3, 0x9`, indexed by frame modulo
four in the normal long-distance path. With four valid cascades this updates
two cascades per frame. Replacing the table with `0xF` doubles map-update count
to four per frame. See `SHADOW_TEMPORAL_PARTITIONING.md`.

## Required measurements

- total visible and shadowed local lights;
- lights per 8x8 tile, average and maximum;
- tile-list build CPU/GPU time;
- deferred-lighting GPU time with tiled on/off;
- shadow-map generation CPU/GPU time to prove it is unchanged;
- buffer sizes, clears, barriers, and dispatch dimensions;
- left/right-eye light-index and shadow-index equivalence;
- low-light, downtown, dense interior, and combat scenes.

## Verdicts

| Claim | Verdict |
|---|---|
| FO4VR contains a tiled deferred-lighting implementation | `CONFIRMED` |
| Stock contains a direct VR gate that disables tiled execution | `CONFIRMED` |
| The local port removes all five required allocation/execution gates | `CONFIRMED` source and binary signatures |
| Tiled lighting reduces shadow-map CPU generation | `DISPUTE` |
| Tiled lighting can reduce many-light deferred sampling cost | `DESIGN INTENT`, measure |
| Four active cascades are a performance optimization | `DISPUTE` |

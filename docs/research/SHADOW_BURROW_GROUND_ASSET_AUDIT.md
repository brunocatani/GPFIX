# FO4VR Burrow Ground Shadow Asset Audit

**Status:** vanilla asset mechanism confirmed; runtime submission still pending

## Question

Fallout 4 is reported to keep two overlapping ground layers so creatures can
emerge from below ground, with both layers allegedly casting shadows. This
audit tests the stock FO4VR burrow-asset mechanism. It does not assume that
every exterior cell or every modded asset uses the same design.

## Authority and method

The selected MO2 profile is `Test`, and its game path is the local Fallout 4
VR installation. No profile or production file was modified.

Relevant entries were located and extracted read-only from:

```text
Fallout4 - Meshes.ba2
Fallout4 - Materials.ba2
```

Archive operations used the workspace BSA interface. NIF and BGSM inspection
used the workspace NIF/material interface. Extracted research copies live
under GPFIX `.research_extract` and are not production assets.

## Molerat ambush furniture

Both stock molerat furniture variants contain two nearly coincident large
ordinary `BSTriShape` surfaces:

| NIF | Animated surface | Stable surface | Approximate local dimensions |
|---|---|---|---|
| `MoleratAmbushShortFurniture.nif` | `Slide2:0`, block 183 | `DirtMound001:0`, block 187 | both about `250 x 267 x 74` |
| `MoleratAmbushLongFurniture.nif` | `Slide2:0`, block 200 | `DirtMound001:0`, block 204 | same two-surface design |

The surfaces are not duplicate copies:

- `Slide2` uses `MirelurkAmbushRollingDirt.BGSM`, owns an alpha property, and
  its lighting property is controlled by a
  `BSLightingShaderPropertyFloatController`.
- `DirtMound001` uses `MirelurkAmbushDirt.BGSM`, has no property controller,
  and is the stable mound.
- The NIF contains `waiting`, `Open`, and `opened` controller sequences.

The embedded lighting-property flags are intentionally different:

| Surface | Embedded `Cast_Shadows` |
|---|---|
| animated `Slide2` / rolling dirt | clear |
| stable `DirtMound001` | set |

The same flag split exists in both the long and short files.

## Mirelurk ambush furniture

The stock mirelurk files repeat the same contract:

- `MirelurkAmbushFurniture.nif`;
- `MirelurkAmbushHiddenFurniture.nif`;
- `MirelurkHunterAmbushHiddenFurniture.nif`.

Each contains an animated `RollingRocks:0` surface and a stable
`DirtMound:0` surface with closely overlapping bounds. The hidden mirelurk
pair is approximately `250 x 267 x 67`; the hunter variant extends to about
`250 x 338 x 69`.

Their embedded lighting-property flags are also consistent:

| Surface/material | Embedded `Cast_Shadows` |
|---|---|
| `RollingRocks` / `MirelurkAmbushRollingGravel.BGSM` | clear |
| `DirtMound` / `MirelurkAmbushGravel.BGSM` | set |

The rolling property owns the float controller; the stable mound does not.

## Interpretation

The stock assets confirm a localized two-surface burrow effect, but they
dispute the claim that both authored burrow surfaces are intended to cast
shadows. Bethesda marks only the stable mound as a caster and deliberately
clears `Cast_Shadows` on the animated rolling/slide surface.

This does not prove that the runtime always follows the asset flag. The
recovered central collector uses the effective `NiAVObject::ShadowCaster()`
gate, and the exact load/update function that converts BGSM/NIF cast-shadow
state into that effective object flag is not yet recovered. External BGSM or
mod overrides can also change the live result.

The finding also does not exclude unrelated overlap between:

- landscape and LOD landscape;
- precombined and ordinary geometry;
- full-detail and transition geometry;
- settlement or destructible replacements;
- mod-added meshes.

Those are separate runtime identities and must not be grouped under one
hard-coded “lower ground” rule.

## Optimization consequence

Do not reject a caster because its node or material name contains `Slide`,
`Rolling`, `DirtMound`, `ground`, or `burrow`. The animated surface is needed
for the opening effect, and other assets or mods may legitimately enable its
shadow.

The correct optimization remains generic:

1. capture the two live object/pass identities;
2. confirm their effective caster flags;
3. record whether both reach the same shadow output in the same frame;
4. measure whether the deeper surface ever wins depth;
5. reject only through a conservative light-space occlusion proof or a
   verified effective no-shadow flag.

## Verdicts

| Claim | Verdict |
|---|---|
| Vanilla burrow furniture contains two overlapping ground-like surfaces | `CONFIRMED` |
| Both vanilla-authored burrow surfaces set `Cast_Shadows` | `DISPUTE` |
| The animated rolling/slide surface is controller-driven | `CONFIRMED` |
| Only the stable mound is authored as the shadow caster | `CONFIRMED` in embedded NIF property flags |
| Both surfaces nevertheless submit live shadow passes | `INCONCLUSIVE`; runtime capture required |
| A global second terrain layer causes Boston shadow cost | `INCONCLUSIVE`; not established by these assets |
| Name-based lower-ground rejection is safe | `DISPUTE` |


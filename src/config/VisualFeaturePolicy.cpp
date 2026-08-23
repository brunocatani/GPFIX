#include "config/VisualFeaturePolicy.h"

#include <array>
#include <cctype>
#include <cstddef>
#include <exception>
#include <string>
#include <unordered_set>
#include <utility>

namespace gpfix::config
{
    namespace
    {
        [[nodiscard]] std::string_view trim(std::string_view value) noexcept
        {
            while (!value.empty() &&
                   std::isspace(static_cast<unsigned char>(value.front()))) {
                value.remove_prefix(1);
            }
            while (!value.empty() &&
                   std::isspace(static_cast<unsigned char>(value.back()))) {
                value.remove_suffix(1);
            }
            return value;
        }

        [[nodiscard]] std::string lower(std::string_view value)
        {
            std::string result;
            result.reserve(value.size());
            for (const auto character : value) {
                result.push_back(static_cast<char>(
                    std::tolower(static_cast<unsigned char>(character))));
            }
            return result;
        }

        [[nodiscard]] std::optional<bool> parseBoolean(
            std::string_view value)
        {
            const auto normalized = lower(trim(value));
            if (normalized == "1" || normalized == "true" ||
                normalized == "yes" || normalized == "on") {
                return true;
            }
            if (normalized == "0" || normalized == "false" ||
                normalized == "no" || normalized == "off") {
                return false;
            }
            return std::nullopt;
        }

        [[nodiscard]] VisualFeaturePolicyParseResult reject(
            const std::size_t line,
            std::string diagnostic)
        {
            return {
                .diagnostic = "line " + std::to_string(line) + ": " +
                    std::move(diagnostic),
            };
        }
    }

    VisualFeaturePolicyParseResult parseVisualFeaturePolicy(
        const std::string_view source) noexcept
    {
        try {
            VisualFeaturePolicy policy;
            std::string section;
            std::unordered_set<std::string> assignedKeys;
            std::size_t lineNumber = 0;
            std::size_t cursor = 0;

            while (cursor <= source.size()) {
                ++lineNumber;
                const auto end = source.find_first_of("\r\n", cursor);
                auto line = trim(source.substr(
                    cursor,
                    end == std::string_view::npos ?
                        source.size() - cursor : end - cursor));
                if (end == std::string_view::npos) {
                    cursor = source.size() + 1;
                } else {
                    cursor = end + 1;
                    if (source[end] == '\r' && cursor < source.size() &&
                        source[cursor] == '\n') {
                        ++cursor;
                    }
                }

                if (line.empty() || line.front() == ';' ||
                    line.front() == '#') {
                    continue;
                }
                if (line.front() == '[') {
                    if (line.back() != ']') {
                        return reject(lineNumber, "malformed section header");
                    }
                    section = lower(trim(line.substr(1, line.size() - 2)));
                    if (section.empty()) {
                        return reject(lineNumber, "empty section name");
                    }
                    continue;
                }

                const auto equals = line.find('=');
                if (equals == std::string_view::npos) {
                    return reject(lineNumber, "expected key=value");
                }
                const auto key = lower(trim(line.substr(0, equals)));
                auto value = trim(line.substr(equals + 1));
                const auto comment = value.find_first_of(";#");
                if (comment != std::string_view::npos) {
                    value = trim(value.substr(0, comment));
                }
                if (key.empty() || value.empty()) {
                    return reject(lineNumber, "empty key or value");
                }

                const auto managedSection = section == "vrdisplay" ||
                    section == "display" || section == "worldcamera" ||
                    section == "sao" || section == "sslr" ||
                    section == "cubemaps" ||
                    section == "focusshadows" || section == "water";
                if (!managedSection) {
                    continue;
                }
                const auto parsed = parseBoolean(value);
                if (!parsed) {
                    return reject(
                        lineNumber,
                        "managed Boolean '" + key +
                            "' must be 0/1, true/false, yes/no, or on/off");
                }
                const auto qualifiedKey = section + "." + key;
                if (!assignedKeys.insert(qualifiedKey).second) {
                    return reject(
                        lineNumber,
                        "duplicate managed key '" + qualifiedKey + "'");
                }

                bool* destination = nullptr;
                if (section == "vrdisplay") {
                    if (key == "bprecipitationocclusion") {
                        destination = &policy.precipitationOcclusion;
                    } else if (key == "ballowimagespacemodifiers") {
                        destination = &policy.imageSpaceModifiers;
                    } else if (key == "bvrallowsao") {
                        destination = &policy.sao;
                    } else if (key == "bvrallowscreenspacereflections") {
                        destination = &policy.screenSpaceReflections;
                    } else if (
                        key ==
                        "bvrallowscreenspacesubsurfacescattering") {
                        destination =
                            &policy.screenSpaceSubsurfaceScattering;
                    } else if (key == "blensflarevr") {
                        destination = &policy.lensFlare;
                    } else if (key == "bvrallowfocusshadows") {
                        destination = &policy.focusShadows;
                    }
                } else if (section == "display" && key == "busesunbeams") {
                    destination = &policy.sunbeams;
                } else if (section == "sao") {
                    if (key == "benablestereofix") {
                        destination = &policy.saoStereoFix;
                    } else if (key == "busehbao") {
                        destination = &policy.saoHbao;
                    } else if (key == "busegtao") {
                        destination = &policy.saoGtao;
                    }
                } else if (section == "worldcamera" &&
                           key == "bextendedfarplane") {
                    destination = &policy.extendedWorldFarPlane;
                } else if (section == "sslr") {
                    if (key == "benablefullfix") {
                        destination = &policy.sslrFullFix;
                    } else if (key == "benableworldradiance") {
                        destination = &policy.sslrWorldRadiance;
                    } else if (key == "brawreflectionworld") {
                        destination = &policy.rawReflectionWorld;
                    } else if (key == "brawcubemapworld") {
                        destination = &policy.rawCubemapWorld;
                    }
                } else if (section == "cubemaps" &&
                           key == "benablestereofix") {
                    destination = &policy.cubemapStereoFix;
                } else if (section == "focusshadows" &&
                           key == "benableresourcefix") {
                    destination = &policy.focusShadowResourceFix;
                } else if (section == "water") {
                    if (key == "benablestereofix") {
                        destination = &policy.waterReflectionStereoFix;
                    } else if (key == "benablefarstereofix") {
                        destination = &policy.farWaterReflectionStereoFix;
                    } else if (key == "bshowraydirection") {
                        destination =
                            &policy.waterReflectionRayDiagnostic;
                    }
                }

                if (!destination) {
                    return reject(
                        lineNumber,
                        "unknown managed key '" + qualifiedKey + "'");
                }
                *destination = *parsed;
            }

            if (policy.rawReflectionWorld && policy.rawCubemapWorld) {
                return {
                    .diagnostic =
                        "SSLR.bRawReflectionWorld and SSLR.bRawCubemapWorld cannot both be enabled",
                };
            }
            if (policy.saoHbao && policy.saoGtao) {
                return {
                    .diagnostic =
                        "SAO.bUseHBAO and SAO.bUseGTAO cannot both be enabled",
                };
            }

            return { .policy = policy };
        } catch (const std::exception& error) {
            return { .diagnostic = error.what() };
        } catch (...) {
            return { .diagnostic = "unknown parser failure" };
        }
    }

    std::string_view visualFeaturePolicyTemplate() noexcept
    {
        return R"ini(# GPFIX owns these Fallout4VR visual feature gates.
# Saving this file applies valid changes in-game within 250 ms.
# Invalid saves are rejected as one transaction; the last valid policy remains active.

[VRDisplay]
bPrecipitationOcclusion=1
bAllowImageSpaceModifiers=1
bVrAllowSAO=1
bVrAllowScreenSpaceReflections=1
bVrAllowScreenSpaceSubsurfaceScattering=1
bLensFlareVr=1
bVrAllowFocusShadows=0

[Display]
bUseSunbeams=1

[SAO]
# GPFIX correction only. bVrAllowSAO above controls whether AO exists.
# 1 uses stereo-safe raw AO and horizontal blur; 0 uses both stock shaders.
bEnableStereoFix=1
# With the stereo fix enabled: 1 uses 8x4 horizon-based AO; 0 uses corrected
# Bethesda SAO. HBAO creation failure falls back to corrected SAO.
bUseHBAO=0
# With the stereo fix enabled: 1 uses AO-only 3x6 visibility-bitmask GTAO.
# bUseHBAO and bUseGTAO are mutually exclusive.
bUseGTAO=0

[WorldCamera]
# Extends only the verified main-world camera from the stock ~50000-unit
# planar far plane to 100000. Shadow, UI, scope, and reflection cameras are
# left untouched. Save with 0/1 for a live headset A/B.
bExtendedFarPlane=1

[SSLR]
# 1 binds the coordinated GPFIX SSLR blur, prepass, and raytrace shaders.
# 0 binds their stock versions. Cubemap correction is controlled separately.
bEnableFullFix=1
# 1 adds the persistent world-direction radiance cache to the fixed SSLR
# raytrace. 0 keeps current-screen SSLR only. Requires bEnableFullFix=1.
bEnableWorldRadiance=1
# With the full fix enabled: 1 shows raw SSLR without cubemaps or material
# modulation. Leave both raw-world keys at 0 for the corrected normal game.
bRawReflectionWorld=1
# With the full fix enabled: 1 shows only the corrected surface-anchored
# cubemap. The two raw-world keys are mutually exclusive.
bRawCubemapWorld=0

[Cubemaps]
# 1 uses the surface-anchored stereo correction; 0 uses the stock direction.
# This also changes the raw cubemap world, so it is a direct live A/B.
bEnableStereoFix=1

[FocusShadows]
# GPFIX correction only. bVrAllowFocusShadows above controls the feature.
# 1 binds the complete focus-frustum map; 0 keeps the stock map binding.
bEnableResourceFix=1

[Water]
# Controls the close, full-quality water pass only.
bEnableStereoFix=1
# Controls the separate far/LOD water pass only.
bEnableFarStereoFix=1
# Close-water diagnostic only: 1 replaces reflection
# radiance with the current water-ray stage encoded as RGB.
bShowRayDirection=0
)ini";
    }
}

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace gpfix::config
{
    enum class SaoMode : std::uint8_t
    {
        vanilla = 0,
        corrected = 1,
        hbao = 2,
        gtao = 3,
    };

    struct VisualFeaturePolicy final
    {
        bool precipitationOcclusion{ true };
        bool imageSpaceModifiers{ true };
        bool sao{ true };
        bool screenSpaceReflections{ true };
        bool screenSpaceSubsurfaceScattering{ true };
        bool lensFlare{ true };
        bool focusShadows{};
        bool sunbeams{ true };
        SaoMode saoMode{ SaoMode::corrected };
        bool extendedWorldFarPlane{ true };
        bool sslrFullFix{ true };
        bool sslrWorldRadiance{ true };
        bool cubemapStereoFix{ true };
        bool rawReflectionWorld{ true };
        bool rawCubemapWorld{};
        bool focusShadowResourceFix{ true };
        bool waterReflectionStereoFix{ true };
        bool farWaterReflectionStereoFix{ true };
        bool waterReflectionRayDiagnostic{};
        bool scopedDirectionalAccumulation{};
        bool sharedCascadeReplay{};
        std::uint8_t shadowProfilerLevel{};

        [[nodiscard]] bool operator==(
            const VisualFeaturePolicy&) const noexcept = default;
    };

    struct VisualFeaturePolicyParseResult final
    {
        std::optional<VisualFeaturePolicy> policy;
        std::string diagnostic;
    };

    [[nodiscard]] VisualFeaturePolicyParseResult parseVisualFeaturePolicy(
        std::string_view source) noexcept;

    [[nodiscard]] std::string_view visualFeaturePolicyTemplate() noexcept;
}

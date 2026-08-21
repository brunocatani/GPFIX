#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace gpfix::config
{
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
        bool extendedWorldFarPlane{ true };
        bool sslrFullFix{ true };
        bool rawReflectionWorld{ true };
        bool waterReflectionStereoFix{ true };
        bool farWaterReflectionStereoFix{ true };
        bool waterReflectionRayDiagnostic{};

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

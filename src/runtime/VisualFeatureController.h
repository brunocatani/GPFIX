#pragma once

#include "config/VisualFeaturePolicy.h"

#include <cstdint>

namespace gpfix::runtime
{
    enum class ReflectionWorldMode : std::uint8_t
    {
        corrected,
        rawSslr,
        rawCubemap,
    };

    [[nodiscard]] bool startVisualFeatureController() noexcept;
    [[nodiscard]] config::SaoMode saoMode() noexcept;
    [[nodiscard]] bool extendedWorldFarPlaneEnabled() noexcept;
    [[nodiscard]] bool sslrFullFixEnabled() noexcept;
    [[nodiscard]] bool sslrWorldRadianceEnabled() noexcept;
    [[nodiscard]] bool cubemapStereoFixEnabled() noexcept;
    [[nodiscard]] ReflectionWorldMode reflectionWorldMode() noexcept;
    [[nodiscard]] bool focusShadowResourceFixEnabled() noexcept;
    [[nodiscard]] bool waterReflectionStereoFixEnabled() noexcept;
    [[nodiscard]] bool farWaterReflectionStereoFixEnabled() noexcept;
    [[nodiscard]] bool waterReflectionRayDiagnosticEnabled() noexcept;
    [[nodiscard]] bool stockShadowAccumulationEnabled() noexcept;
}

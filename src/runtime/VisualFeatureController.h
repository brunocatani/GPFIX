#pragma once

namespace gpfix::runtime
{
    [[nodiscard]] bool startVisualFeatureController() noexcept;
    [[nodiscard]] bool extendedWorldFarPlaneEnabled() noexcept;
    [[nodiscard]] bool sslrFullFixEnabled() noexcept;
    [[nodiscard]] bool rawReflectionWorldEnabled() noexcept;
    [[nodiscard]] bool waterReflectionStereoFixEnabled() noexcept;
    [[nodiscard]] bool farWaterReflectionStereoFixEnabled() noexcept;
    [[nodiscard]] bool waterReflectionRayDiagnosticEnabled() noexcept;
}

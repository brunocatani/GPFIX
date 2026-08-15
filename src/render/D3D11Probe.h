#pragma once

#include <cstdint>

namespace gpfix::render
{
    struct ProbeSnapshot
    {
        bool importInstalled{};
        bool deviceCaptured{};
        bool methodHooksInstalled{};
        std::uint64_t deviceCreationCalls{};
        std::uint64_t shaderCount{};
        std::uint64_t droppedShaderCount{};
        std::uint64_t saoRawAoReplacementAttempts{};
        std::uint64_t saoRawAoReplacementAccepted{};
        std::uint64_t saoRawAoStockFallbacks{};
        std::uint64_t saoBlurReplacementAttempts{};
        std::uint64_t saoBlurReplacementAccepted{};
        std::uint64_t saoBlurStockFallbacks{};
        std::uint64_t sslrBlurVertexReplacementAttempts{};
        std::uint64_t sslrBlurVertexReplacementAccepted{};
        std::uint64_t sslrBlurVertexStockFallbacks{};
        std::uint64_t sslrPrepassReplacementAttempts{};
        std::uint64_t sslrPrepassReplacementAccepted{};
        std::uint64_t sslrPrepassStockFallbacks{};
        std::uint64_t sslrRaytraceReplacementAttempts{};
        std::uint64_t sslrRaytraceReplacementAccepted{};
        std::uint64_t sslrRaytraceStockFallbacks{};
        std::uint64_t directionalShadowReplacementAttempts{};
        std::uint64_t directionalShadowReplacementAccepted{};
        std::uint64_t directionalShadowStockFallbacks{};
        std::uint64_t reflectionCompositeReplacementAttempts{};
        std::uint64_t reflectionCompositeReplacementAccepted{};
        std::uint64_t reflectionCompositeStockFallbacks{};
    };

    [[nodiscard]] bool installEarlyD3D11Probe() noexcept;
    [[nodiscard]] bool startProbeReporter() noexcept;
    [[nodiscard]] ProbeSnapshot probeSnapshot() noexcept;
}

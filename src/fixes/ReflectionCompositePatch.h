#pragma once

#include <cstddef>
#include <span>
#include <vector>

namespace gpfix::fixes
{
    // Diagnostic transformation for the exact active FO4VR DFComposite PS.
    // It derives eye identity from packed render-target X, restores each eye's
    // CB12[59]/[60] origin relative to their midpoint, retains the decoded
    // G-buffer normal, and replaces only the incident vector with view-space
    // (0, 0, -1). Array slice, LOD, cube sampling, and color processing remain
    // active; SSLR and later output modulation stay excluded. This is the
    // complementary isolation for the incident-path result.
    [[nodiscard]] bool patchStockReflectionCompositeConstantIncidentCubemap(
        std::span<const std::byte> stockBytecode,
        std::vector<std::byte>& patchedBytecode) noexcept;
}

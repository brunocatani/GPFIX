#pragma once

#include <cstddef>
#include <span>
#include <vector>

namespace gpfix::fixes
{
    // Diagnostic transformation for the exact active FO4VR DFComposite PS.
    // It derives eye identity from packed render-target X, restores each eye's
    // CB12[59]/[60] origin relative to their midpoint, and replaces only the
    // decoded G-buffer normal with view-space (0, 0, -1). The live incident
    // vector, array slice, LOD, cube sampling, and color processing remain
    // active; SSLR and later output modulation stay excluded. If the stereo
    // symptom survives, the incident path owns it; if it disappears, the
    // sampled normal path owns it.
    [[nodiscard]] bool patchStockReflectionCompositeConstantNormalCubemap(
        std::span<const std::byte> stockBytecode,
        std::vector<std::byte>& patchedBytecode) noexcept;
}

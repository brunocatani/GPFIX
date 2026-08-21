#pragma once

#include <cstddef>
#include <span>
#include <vector>

namespace gpfix::fixes
{
    // Correct the cubemap direction in each exact FO4VR DFComposite shader.
    [[nodiscard]] bool patchStockReflectionCompositeSurfaceAnchoredCubemap(
        std::span<const std::byte> stockBytecode,
        std::vector<std::byte>& patchedBytecode) noexcept;

    // Write the raw raytrace-source color. Vanilla cubemaps, stock validity
    // blending, and final material modulation do not affect this diagnostic
    // output; the selected raytrace shader may add GPFIX-owned world history.
    [[nodiscard]] bool patchStockReflectionCompositeRawSslr(
        std::span<const std::byte> stockBytecode,
        std::vector<std::byte>& patchedBytecode) noexcept;
}

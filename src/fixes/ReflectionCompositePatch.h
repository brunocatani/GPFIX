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

    // Write the raw, stock-scaled SSLR color. Cubemaps, SSLR validity blending,
    // and final material modulation do not affect this diagnostic output.
    [[nodiscard]] bool patchStockReflectionCompositeRawSslr(
        std::span<const std::byte> stockBytecode,
        std::vector<std::byte>& patchedBytecode) noexcept;
}

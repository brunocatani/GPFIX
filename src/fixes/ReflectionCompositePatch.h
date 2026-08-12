#pragma once

#include <cstddef>
#include <span>
#include <vector>

namespace gpfix::fixes
{
    // Diagnostic transformation for the exact active FO4VR DFComposite PS.
    // It fixes only the cube lookup direction at +Z while preserving the stock
    // array slice, LOD, sample, and color processing. It removes SSLR and later
    // output modulation so direction can be isolated from slice/LOD ownership.
    [[nodiscard]] bool patchStockReflectionCompositeFixedDirectionCubemap(
        std::span<const std::byte> stockBytecode,
        std::vector<std::byte>& patchedBytecode) noexcept;
}

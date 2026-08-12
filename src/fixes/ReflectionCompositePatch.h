#pragma once

#include <cstddef>
#include <span>
#include <vector>

namespace gpfix::fixes
{
    // Diagnostic transformation for the exact active FO4VR DFComposite PS.
    // It restores the stock dynamic cube direction but derives both eye-index
    // uses from the packed render-target X coordinate instead of EYEINDEX. It
    // preserves the stock array slice, LOD, sample, and color processing while
    // removing SSLR and later output modulation for direct cubemap observation.
    [[nodiscard]] bool patchStockReflectionCompositePackedEyeCubemap(
        std::span<const std::byte> stockBytecode,
        std::vector<std::byte>& patchedBytecode) noexcept;
}

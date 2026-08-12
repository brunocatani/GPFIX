#pragma once

#include <cstddef>
#include <span>
#include <vector>

namespace gpfix::fixes
{
    // Diagnostic transformation for the exact active FO4VR DFComposite PS.
    // It preserves SSLR RGB, replaces the cubemap-array sample with black, and
    // removes only the t14 alpha blend so RGB disagreement can be separated
    // from per-eye validity disagreement.
    [[nodiscard]] bool patchStockReflectionCompositeSslrColorOnly(
        std::span<const std::byte> stockBytecode,
        std::vector<std::byte>& patchedBytecode) noexcept;
}

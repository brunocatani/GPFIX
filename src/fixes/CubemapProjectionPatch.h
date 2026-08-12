#pragma once

#include <cstddef>
#include <span>
#include <vector>

namespace gpfix::fixes
{
    // Diagnostic transformation for the exact active FO4VR DFComposite PS.
    // Packed-X eye isolation remains untouched; only the eye-indexed inverse
    // projection row selector is made shared so both eyes use the left rows.
    [[nodiscard]] bool patchStockCubemapProjectionPixel(
        std::span<const std::byte> stockBytecode,
        std::vector<std::byte>& patchedBytecode) noexcept;
}

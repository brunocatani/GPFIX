#pragma once

#include <cstddef>
#include <span>
#include <vector>

namespace gpfix::fixes
{
    [[nodiscard]] bool patchStockFocusShadowSharedLightProjection(
        std::span<const std::byte> stockBytecode,
        std::vector<std::byte>& patchedBytecode) noexcept;
}

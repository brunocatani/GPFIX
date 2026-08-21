#pragma once

#include <cstddef>
#include <span>
#include <vector>

namespace gpfix::fixes
{
    [[nodiscard]] bool patchStockWaterReflectionStereoUv(
        std::span<const std::byte> stockBytecode,
        std::vector<std::byte>& patchedBytecode) noexcept;
}

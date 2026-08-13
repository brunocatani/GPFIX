#pragma once

#include <cstddef>
#include <span>
#include <vector>

namespace gpfix::fixes
{
    // The exact stock focus-shadow shader selects uninitialized alternate
    // reconstruction rows when reverse depth is <= 0.01. Make that predicate
    // unreachable so both eyes retain the finite regular reconstruction path.
    [[nodiscard]] bool patchStockFocusShadowNearDepthReconstruction(
        std::span<const std::byte> stockBytecode,
        std::vector<std::byte>& patchedBytecode) noexcept;
}

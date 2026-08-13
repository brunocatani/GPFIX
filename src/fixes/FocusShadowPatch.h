#pragma once

#include <cstddef>
#include <span>
#include <vector>

namespace gpfix::fixes
{
    // FO4VR binds two shape-compatible shadow arrays to slots 4
    // and 5 for this pass. Redirect only the exact stock focus-shadow shader's
    // declaration and two comparison samples from slot 5 to slot 4 so runtime
    // testing can determine which resource owns the projected sun-view fault.
    [[nodiscard]] bool patchStockFocusShadowMapResource(
        std::span<const std::byte> stockBytecode,
        std::vector<std::byte>& patchedBytecode) noexcept;
}

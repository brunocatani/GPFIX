#pragma once

#include <cstddef>
#include <span>
#include <vector>

namespace gpfix::fixes
{
    // Diagnostic transformation for the exact active FO4VR DFComposite PS.
    // It derives eye identity from packed render-target X and restores each
    // eye's CB12[59]/[60] origin relative to their midpoint before the stock
    // reflection-vector calculation. Array slice, LOD, cube sampling, and
    // color processing remain stock; SSLR and later output modulation stay
    // excluded so the cubemap correction can be observed directly.
    [[nodiscard]] bool patchStockReflectionCompositeCyclopeanCubemap(
        std::span<const std::byte> stockBytecode,
        std::vector<std::byte>& patchedBytecode) noexcept;
}

#pragma once

#include <cstddef>
#include <span>
#include <vector>

namespace gpfix::fixes
{
    // Diagnostic transformation for the exact active FO4VR DFComposite PS.
    // It preserves the stock cube-array sample and color processing, removes
    // the SSLR blend, then writes the processed cubemap color directly to o0
    // so SSLR and later material/lighting disagreement are excluded.
    [[nodiscard]] bool patchStockReflectionCompositeRawCubemap(
        std::span<const std::byte> stockBytecode,
        std::vector<std::byte>& patchedBytecode) noexcept;
}

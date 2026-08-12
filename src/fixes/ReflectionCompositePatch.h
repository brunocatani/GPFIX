#pragma once

#include <cstddef>
#include <span>
#include <vector>

namespace gpfix::fixes
{
    // Diagnostic transformation for the exact active FO4VR DFComposite PS.
    // It preserves the stock t14 sample coordinates and SSLR color scale,
    // removes the cubemap and validity blend, then writes that scaled raw SSLR
    // color directly to o0 so later material/lighting disagreement is excluded.
    [[nodiscard]] bool patchStockReflectionCompositeRawSslr(
        std::span<const std::byte> stockBytecode,
        std::vector<std::byte>& patchedBytecode) noexcept;
}

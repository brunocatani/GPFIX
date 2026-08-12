#pragma once

#include <cstddef>
#include <span>
#include <vector>

namespace gpfix::fixes
{
    // Diagnostic transformation for the exact active FO4VR DFComposite PS.
    // It preserves the complete SSLR path and replaces only the cubemap-array
    // sample with black so the composite exposes SSLR without cube fallback.
    [[nodiscard]] bool patchStockReflectionCompositeSslrOnly(
        std::span<const std::byte> stockBytecode,
        std::vector<std::byte>& patchedBytecode) noexcept;
}

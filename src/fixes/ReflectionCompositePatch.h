#pragma once

#include <cstddef>
#include <span>
#include <vector>

namespace gpfix::fixes
{
    // Diagnostic transformation for the exact active FO4VR DFComposite PS.
    // It reloads the packed-X-selected ordinary inverse projection after the
    // stock shader has destroyed its original register, reconstructs the live
    // eye-relative surface, and shifts it to the midpoint of the two captured
    // eye origins. The decoded G-buffer normal, shared inverse-view rotation,
    // array slice, LOD, cube sampling, and color processing remain active;
    // SSLR and later output modulation stay excluded during headset validation.
    [[nodiscard]] bool patchStockReflectionCompositeSurfaceAnchoredCubemap(
        std::span<const std::byte> stockBytecode,
        std::vector<std::byte>& patchedBytecode) noexcept;
}

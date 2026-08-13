#pragma once

#include <cstddef>
#include <span>
#include <vector>

namespace gpfix::fixes
{
    // Diagnostic transformation for the exact active FO4VR DFComposite PS.
    // It reconstructs each eye's surface position with the valid ordinary
    // inverse projection, then adds that eye's offset from the head midpoint
    // before normalization. Both eyes therefore derive their incident ray
    // from the same physical surface point and one cyclopean origin. The
    // decoded G-buffer normal, shared inverse-view rotation, array slice, LOD,
    // cube sampling, and color processing remain active; SSLR and later output
    // modulation stay excluded while this ray is validated in the headset.
    [[nodiscard]] bool patchStockReflectionCompositeSurfaceAnchoredCubemap(
        std::span<const std::byte> stockBytecode,
        std::vector<std::byte>& patchedBytecode) noexcept;
}

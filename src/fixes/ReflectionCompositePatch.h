#pragma once

#include <cstddef>
#include <span>
#include <vector>

namespace gpfix::fixes
{
    // Diagnostic transformation for the exact active FO4VR DFComposite PS.
    // It derives a shared dynamic incident ray from packed eye-local X and the
    // center of the two ordinary inverse projections. The decoded G-buffer
    // normal, shared inverse-view rotation, array slice, LOD, cube sampling,
    // and color processing remain active; SSLR and later output modulation
    // stay excluded while the cyclopean ray is validated in the headset.
    [[nodiscard]] bool patchStockReflectionCompositeCyclopeanRayCubemap(
        std::span<const std::byte> stockBytecode,
        std::vector<std::byte>& patchedBytecode) noexcept;
}

#include "PCH.h"

#include "fixes/ReflectionCompositeFix.h"

#include "fixes/ReflectionCompositePatch.h"

namespace gpfix::fixes
{
    ReflectionCompositeBytecodeSelection selectReflectionCompositePixelShader(
        const void* bytecode,
        std::size_t bytecodeLength,
        const ReflectionCompositeRuntimeMode mode,
        std::vector<std::byte>& patchStorage) noexcept
    {
        patchStorage.clear();
        const auto identity =
            diagnostics::identifyShader(bytecode, bytecodeLength);
        if (!isStockReflectionCompositePixel(identity)) {
            return {
                bytecode,
                bytecodeLength,
                ReflectionCompositeReplacement::none,
                false,
            };
        }

        const auto stockBytes = std::span<const std::byte>{
            static_cast<const std::byte*>(bytecode),
            bytecodeLength,
        };
        ReflectionCompositeReplacement replacement{};
        bool patched{};
        switch (mode) {
        case ReflectionCompositeRuntimeMode::correctedComposite:
            replacement =
                ReflectionCompositeReplacement::surfaceAnchoredCubemap;
            patched = patchStockReflectionCompositeSurfaceAnchoredCubemap(
                stockBytes,
                patchStorage);
            break;
        case ReflectionCompositeRuntimeMode::rawSslrIsolation:
            replacement = ReflectionCompositeReplacement::rawSslrIsolation;
            patched = patchStockReflectionCompositeRawSslr(
                stockBytes,
                patchStorage);
            break;
        case ReflectionCompositeRuntimeMode::rawCubemapIsolation:
            replacement =
                ReflectionCompositeReplacement::rawCubemapIsolation;
            patched = patchStockReflectionCompositeRawCubemap(
                stockBytes,
                patchStorage);
            break;
        case ReflectionCompositeRuntimeMode::rawStockCubemapIsolation:
            replacement =
                ReflectionCompositeReplacement::rawStockCubemapIsolation;
            patched = patchStockReflectionCompositeRawStockCubemap(
                stockBytes,
                patchStorage);
            break;
        }
        if (patched) {
            return {
                patchStorage.data(),
                patchStorage.size(),
                replacement,
                true,
            };
        }
        return {
            bytecode,
            bytecodeLength,
            replacement,
            false,
        };
    }
}

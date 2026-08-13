#include "PCH.h"

#include "fixes/ReflectionCompositeFix.h"

#include "fixes/ReflectionCompositePatch.h"

namespace gpfix::fixes
{
    ReflectionCompositeBytecodeSelection selectReflectionCompositePixelShader(
        const void* bytecode,
        std::size_t bytecodeLength,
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
        if (patchStockReflectionCompositeConstantIncidentCubemap(
                stockBytes,
                patchStorage)) {
            return {
                patchStorage.data(),
                patchStorage.size(),
                ReflectionCompositeReplacement::constantIncidentCubemapDiagnostic,
                true,
            };
        }
        return {
            bytecode,
            bytecodeLength,
            ReflectionCompositeReplacement::constantIncidentCubemapDiagnostic,
            false,
        };
    }
}

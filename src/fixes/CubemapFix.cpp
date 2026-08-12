#include "PCH.h"

#include "fixes/CubemapFix.h"

#include "fixes/CubemapProjectionPatch.h"

namespace gpfix::fixes
{
    CubemapShaderBytecodeSelection selectCubemapPixelShader(
        const void* bytecode,
        std::size_t bytecodeLength,
        std::vector<std::byte>& patchStorage) noexcept
    {
        patchStorage.clear();
        const auto identity =
            diagnostics::identifyShader(bytecode, bytecodeLength);
        if (!isStockActiveCubemapCompositePixel(identity)) {
            return {
                bytecode,
                bytecodeLength,
                CubemapShaderReplacement::none,
                false,
            };
        }

        const auto stockBytes = std::span<const std::byte>{
            static_cast<const std::byte*>(bytecode),
            bytecodeLength,
        };
        if (patchStockCubemapProjectionPixel(stockBytes, patchStorage)) {
            return {
                patchStorage.data(),
                patchStorage.size(),
                CubemapShaderReplacement::sharedProjectionDiagnostic,
                true,
            };
        }
        return {
            bytecode,
            bytecodeLength,
            CubemapShaderReplacement::sharedProjectionDiagnostic,
            false,
        };
    }
}

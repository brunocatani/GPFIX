#include "PCH.h"

#include "fixes/FocusShadowFix.h"

#include "fixes/FocusShadowPatch.h"

namespace gpfix::fixes
{
    FocusShadowBytecodeSelection selectFocusShadowPixelShader(
        const void* bytecode,
        const std::size_t bytecodeLength,
        std::vector<std::byte>& patchStorage) noexcept
    {
        patchStorage.clear();
        const auto identity =
            diagnostics::identifyShader(bytecode, bytecodeLength);
        if (!isStockFocusShadowPixel(identity)) {
            return {
                bytecode,
                bytecodeLength,
                FocusShadowReplacement::none,
                false,
            };
        }

        const auto stockBytes = std::span<const std::byte>{
            static_cast<const std::byte*>(bytecode),
            bytecodeLength,
        };
        if (patchStockFocusShadowSharedLightProjection(
                stockBytes,
                patchStorage)) {
            return {
                patchStorage.data(),
                patchStorage.size(),
                FocusShadowReplacement::sharedLightProjection,
                true,
            };
        }
        return {
            bytecode,
            bytecodeLength,
            FocusShadowReplacement::sharedLightProjection,
            false,
        };
    }
}

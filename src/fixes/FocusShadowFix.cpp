#include "PCH.h"

#include "fixes/FocusShadowFix.h"

#include "diagnostics/FocusShadowCapture.h"
#include "diagnostics/ShaderCatalog.h"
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
        if (!diagnostics::isStockFocusShadowPixel(identity)) {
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
        if (patchStockFocusShadowNearDepthReconstruction(
                stockBytes,
                patchStorage)) {
            return {
                patchStorage.data(),
                patchStorage.size(),
                FocusShadowReplacement::finiteNearDepthReconstruction,
                true,
            };
        }
        return {
            bytecode,
            bytecodeLength,
            FocusShadowReplacement::finiteNearDepthReconstruction,
            false,
        };
    }
}

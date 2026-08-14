#include "fixes/FocusShadowLayerFix.h"

#include "diagnostics/FocusShadowCapture.h"
#include "diagnostics/ShaderCatalog.h"
#include "fixes/FocusShadowLayerPatch.h"

#include <span>

namespace gpfix::fixes
{
    FocusShadowLayerBytecodeSelection selectFocusShadowLayerPixelShader(
        const void* bytecode,
        const std::size_t bytecodeLength,
        std::vector<std::byte>& patchStorage) noexcept
    {
        patchStorage.clear();
        const auto identity = diagnostics::identifyShader(
            bytecode,
            bytecodeLength);
        if (!diagnostics::isStockFocusShadowPixel(identity)) {
            return {
                bytecode,
                bytecodeLength,
                FocusShadowLayerReplacement::none,
                false,
            };
        }

        const auto stockBytes = std::span<const std::byte>{
            static_cast<const std::byte*>(bytecode),
            bytecodeLength,
        };
        if (patchStockFocusShadowArrayLayer(stockBytes, patchStorage)) {
            return {
                patchStorage.data(),
                patchStorage.size(),
                FocusShadowLayerReplacement::arrayLayerOne,
                true,
            };
        }
        return {
            bytecode,
            bytecodeLength,
            FocusShadowLayerReplacement::arrayLayerOne,
            false,
        };
    }
}

#include "PCH.h"

#include "fixes/WaterReflectionFix.h"

#include "fixes/WaterReflectionStereoPatch.h"

namespace gpfix::fixes
{
    WaterReflectionShaderSelection selectWaterReflectionPixelShader(
        const void* bytecode,
        const std::size_t bytecodeLength,
        std::vector<std::byte>& patchStorage) noexcept
    {
        patchStorage.clear();
        const auto identity =
            diagnostics::identifyShader(bytecode, bytecodeLength);
        if (!isStockWaterReflectionPixel(identity)) {
            return {
                bytecode,
                bytecodeLength,
                WaterReflectionReplacement::none,
                false,
            };
        }

        const auto stockBytes = std::span<const std::byte>{
            static_cast<const std::byte*>(bytecode),
            bytecodeLength,
        };
        if (patchStockWaterReflectionStereoUv(
                stockBytes,
                patchStorage)) {
            return {
                patchStorage.data(),
                patchStorage.size(),
                WaterReflectionReplacement::stereoUv,
                true,
            };
        }
        return {
            bytecode,
            bytecodeLength,
            WaterReflectionReplacement::stereoUv,
            false,
        };
    }
}

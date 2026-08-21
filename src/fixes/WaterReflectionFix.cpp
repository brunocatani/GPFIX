#include "PCH.h"

#include "fixes/WaterReflectionFix.h"

#include "fixes/WaterShaderTransformer.h"

#include "gpfix_water_reflection_blend_ps.h"
#include "gpfix_water_reflection_sample_ps.h"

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

        WaterShaderTransformFailure failure{};
        const auto transformed = transformWaterReflectionShader(
            std::span{
                static_cast<const std::byte*>(bytecode),
                bytecodeLength },
            std::as_bytes(std::span{
                gpfix_water_reflection_sample_ps }),
            std::as_bytes(std::span{
                gpfix_water_reflection_blend_ps }),
            patchStorage,
            failure);
        if (transformed) {
            return {
                patchStorage.data(),
                patchStorage.size(),
                WaterReflectionReplacement::perEyeRaytrace,
                true,
            };
        }
        return {
            bytecode,
            bytecodeLength,
            WaterReflectionReplacement::perEyeRaytrace,
            false,
        };
    }
}

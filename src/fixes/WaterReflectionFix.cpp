#include "PCH.h"

#include "fixes/WaterReflectionFix.h"

#include "fixes/WaterShaderTransformer.h"

#include "gpfix_water_reflection_blend_ps.h"
#include "gpfix_water_reflection_direction_ps.h"
#include "gpfix_water_reflection_present_ps.h"
#include "gpfix_water_reflection_sample_ps.h"
#include "gpfix_far_water_reflection_sample_ps.h"

namespace gpfix::fixes
{
    WaterReflectionShaderSelection selectWaterReflectionPixelShader(
        const void* bytecode,
        const std::size_t bytecodeLength,
        std::vector<std::byte>& patchStorage,
        std::vector<std::byte>& diagnosticStorage) noexcept
    {
        patchStorage.clear();
        diagnosticStorage.clear();
        const auto identity =
            diagnostics::identifyShader(bytecode, bytecodeLength);
        const auto closeWater = isStockWaterReflectionPixel(identity);
        const auto farWater = isStockFarWaterReflectionPixel(identity);
        if (!closeWater && !farWater) {
            return {
                bytecode,
                bytecodeLength,
                bytecode,
                bytecodeLength,
                WaterReflectionReplacement::none,
                false,
                false,
            };
        }

        WaterShaderTransformFailure failure{};
        const auto transformed = closeWater ?
            transformWaterReflectionShader(
                std::span{
                    static_cast<const std::byte*>(bytecode),
                    bytecodeLength },
                std::as_bytes(std::span{
                    gpfix_water_reflection_sample_ps }),
                std::as_bytes(std::span{
                    gpfix_water_reflection_blend_ps }),
                patchStorage,
                failure) :
            transformFarWaterReflectionShader(
                std::span{
                    static_cast<const std::byte*>(bytecode),
                    bytecodeLength },
                std::as_bytes(std::span{
                    gpfix_far_water_reflection_sample_ps }),
                std::as_bytes(std::span{
                    gpfix_water_reflection_blend_ps }),
                patchStorage,
                failure);
        WaterShaderTransformFailure diagnosticFailure{};
        const auto diagnosticTransformed = closeWater &&
            transformWaterReflectionShader(
            std::span{
                static_cast<const std::byte*>(bytecode),
                bytecodeLength },
            std::as_bytes(std::span{
                gpfix_water_reflection_direction_ps }),
            std::as_bytes(std::span{
                gpfix_water_reflection_blend_ps }),
            diagnosticStorage,
            diagnosticFailure,
            std::as_bytes(std::span{
                gpfix_water_reflection_present_ps }),
            false);
        if (transformed) {
            return {
                patchStorage.data(),
                patchStorage.size(),
                diagnosticTransformed ? diagnosticStorage.data() :
                    patchStorage.data(),
                diagnosticTransformed ? diagnosticStorage.size() :
                    patchStorage.size(),
                closeWater ?
                    WaterReflectionReplacement::closePerEyeRaytrace :
                    WaterReflectionReplacement::farPerEyeRaytrace,
                true,
                diagnosticTransformed,
            };
        }
        return {
            bytecode,
            bytecodeLength,
            bytecode,
            bytecodeLength,
            closeWater ?
                WaterReflectionReplacement::closePerEyeRaytrace :
                WaterReflectionReplacement::farPerEyeRaytrace,
            false,
            false,
        };
    }
}

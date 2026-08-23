#include "PCH.h"

#include "fixes/SaoFix.h"

#include "gpfix_sao_blur_h_cs.h"
#include "gpfix_gtao_raw_ao_cs.h"
#include "gpfix_hbao_raw_ao_cs.h"
#include "gpfix_sao_raw_ao_cs.h"

namespace gpfix::fixes
{
    ShaderBytecodeSelection selectSaoComputeShader(
        const void* bytecode,
        std::size_t bytecodeLength) noexcept
    {
        const auto identity =
            diagnostics::identifyShader(bytecode, bytecodeLength);
        if (isStockSaoRawAo(identity)) {
            return {
                gpfix_sao_raw_ao_cs,
                sizeof(gpfix_sao_raw_ao_cs),
                SaoShaderReplacement::rawAo,
            };
        }
        if (isStockSaoBlurH(identity)) {
            return {
                gpfix_sao_blur_h_cs,
                sizeof(gpfix_sao_blur_h_cs),
                SaoShaderReplacement::horizontalBlur,
            };
        }
        return { bytecode, bytecodeLength, SaoShaderReplacement::none };
    }

    ShaderBytecodeSelection selectHbaoComputeShader(
        const void* bytecode,
        std::size_t bytecodeLength) noexcept
    {
        const auto identity =
            diagnostics::identifyShader(bytecode, bytecodeLength);
        if (isStockSaoRawAo(identity)) {
            return {
                gpfix_hbao_raw_ao_cs,
                sizeof(gpfix_hbao_raw_ao_cs),
                SaoShaderReplacement::rawAo,
            };
        }
        if (isStockSaoBlurH(identity)) {
            return {
                gpfix_sao_blur_h_cs,
                sizeof(gpfix_sao_blur_h_cs),
                SaoShaderReplacement::horizontalBlur,
            };
        }
        return { bytecode, bytecodeLength, SaoShaderReplacement::none };
    }

    ShaderBytecodeSelection selectGtaoComputeShader(
        const void* bytecode,
        std::size_t bytecodeLength) noexcept
    {
        const auto identity =
            diagnostics::identifyShader(bytecode, bytecodeLength);
        if (isStockSaoRawAo(identity)) {
            return {
                gpfix_gtao_raw_ao_cs,
                sizeof(gpfix_gtao_raw_ao_cs),
                SaoShaderReplacement::rawAo,
            };
        }
        if (isStockSaoBlurH(identity)) {
            return {
                gpfix_sao_blur_h_cs,
                sizeof(gpfix_sao_blur_h_cs),
                SaoShaderReplacement::horizontalBlur,
            };
        }
        return { bytecode, bytecodeLength, SaoShaderReplacement::none };
    }
}

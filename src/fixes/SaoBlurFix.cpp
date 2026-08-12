#include "PCH.h"

#include "fixes/SaoBlurFix.h"

#include "gpfix_sao_blur_h_cs.h"

namespace gpfix::fixes
{
    ShaderBytecodeSelection selectSaoBlurH(
        const void* bytecode,
        std::size_t bytecodeLength) noexcept
    {
        if (!isStockSaoBlurH(
                diagnostics::identifyShader(bytecode, bytecodeLength))) {
            return { bytecode, bytecodeLength, false };
        }
        return {
            gpfix_sao_blur_h_cs,
            sizeof(gpfix_sao_blur_h_cs),
            true,
        };
    }
}

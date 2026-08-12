#include "PCH.h"

#include "fixes/SslrFix.h"

#include "gpfix_sslr_blur_h_vs.h"

namespace gpfix::fixes
{
    SslrShaderBytecodeSelection selectSslrVertexShader(
        const void* bytecode,
        std::size_t bytecodeLength) noexcept
    {
        const auto identity =
            diagnostics::identifyShader(bytecode, bytecodeLength);
        if (isStockSslrBlurHVertex(identity)) {
            return {
                gpfix_sslr_blur_h_vs,
                sizeof(gpfix_sslr_blur_h_vs),
                SslrShaderReplacement::horizontalBlurVertex,
            };
        }
        return { bytecode, bytecodeLength, SslrShaderReplacement::none };
    }
}

#include "PCH.h"

#include "fixes/SslrFix.h"

#include "fixes/SslrRaytracePatch.h"

#include "gpfix_sslr_blur_h_vs.h"
#include "gpfix_sslr_prepass_ps.h"
#include "gpfix_sslr_raytrace_ps.h"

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
                true,
            };
        }
        return {
            bytecode,
            bytecodeLength,
            SslrShaderReplacement::none,
            false,
        };
    }

    SslrShaderBytecodeSelection selectSslrPixelShader(
        const void* bytecode,
        std::size_t bytecodeLength,
        std::vector<std::byte>& patchStorage) noexcept
    {
        patchStorage.clear();
        const auto identity =
            diagnostics::identifyShader(bytecode, bytecodeLength);
        if (isStockSslrPrepassPixel(identity)) {
            return {
                gpfix_sslr_prepass_ps,
                sizeof(gpfix_sslr_prepass_ps),
                SslrShaderReplacement::prepassPixel,
                true,
            };
        }
        if (isStockSslrRaytracePixel(identity)) {
            if constexpr (
                kSslrRaytraceRuntimeMode ==
                SslrRaytraceRuntimeMode::viewSpaceRay) {
                return {
                    gpfix_sslr_raytrace_ps,
                    sizeof(gpfix_sslr_raytrace_ps),
                    SslrShaderReplacement::raytracePixel,
                    true,
                };
            }
            const auto stockBytes = std::span<const std::byte>{
                static_cast<const std::byte*>(bytecode),
                bytecodeLength,
            };
            if (patchStockSslrRaytracePixel(stockBytes, patchStorage)) {
                return {
                    patchStorage.data(),
                    patchStorage.size(),
                    SslrShaderReplacement::raytracePixel,
                    true,
                };
            }
            return {
                bytecode,
                bytecodeLength,
                SslrShaderReplacement::raytracePixel,
                false,
            };
        }
        return {
            bytecode,
            bytecodeLength,
            SslrShaderReplacement::none,
            false,
        };
    }
}

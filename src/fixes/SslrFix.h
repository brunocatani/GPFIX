#pragma once

#include "diagnostics/ShaderCatalog.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace gpfix::fixes
{
    enum class SslrShaderReplacement : std::uint8_t
    {
        none,
        horizontalBlurVertex,
        prepassPixel,
    };

    struct SslrShaderBytecodeSelection
    {
        const void* data{};
        std::size_t size{};
        SslrShaderReplacement replacement{ SslrShaderReplacement::none };

        [[nodiscard]] bool replaced() const noexcept
        {
            return replacement != SslrShaderReplacement::none;
        }
    };

    [[nodiscard]] inline bool isStockSslrBlurHVertex(
        const diagnostics::ShaderIdentity& identity) noexcept
    {
        constexpr std::uint64_t stockHash = 0x45D4CB8E6B37F5E7ull;
        constexpr std::uint64_t stockSize = 800;
        constexpr std::array<std::uint32_t, 4> stockChecksum{
            0xA6CDD478u,
            0xADC1E0F8u,
            0xF45AC193u,
            0xC6BAEB00u,
        };
        return identity.hasDxbcHeader && identity.hash == stockHash &&
            identity.bytecodeSize == stockSize &&
            identity.dxbcChecksum == stockChecksum;
    }

    [[nodiscard]] inline bool isStockSslrPrepassPixel(
        const diagnostics::ShaderIdentity& identity) noexcept
    {
        constexpr std::uint64_t stockHash = 0xBB9FDCC3817DC31Cull;
        constexpr std::uint64_t stockSize = 3080;
        constexpr std::array<std::uint32_t, 4> stockChecksum{
            0xACB92B5Fu,
            0xCC72D1AFu,
            0x2E08AF26u,
            0x715E3A04u,
        };
        return identity.hasDxbcHeader && identity.hash == stockHash &&
            identity.bytecodeSize == stockSize &&
            identity.dxbcChecksum == stockChecksum;
    }

    [[nodiscard]] SslrShaderBytecodeSelection selectSslrVertexShader(
        const void* bytecode,
        std::size_t bytecodeLength) noexcept;
    [[nodiscard]] SslrShaderBytecodeSelection selectSslrPixelShader(
        const void* bytecode,
        std::size_t bytecodeLength) noexcept;
}

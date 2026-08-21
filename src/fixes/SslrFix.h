#pragma once

#include "diagnostics/ShaderCatalog.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace gpfix::fixes
{
    enum class SslrRaytraceRuntimeMode : std::uint8_t
    {
        correctedProjectedDda,
        viewSpaceRay,
    };

    inline constexpr auto kSslrRaytraceRuntimeMode =
        SslrRaytraceRuntimeMode::viewSpaceRay;

    enum class SslrShaderReplacement : std::uint8_t
    {
        none,
        horizontalBlurVertex,
        prepassPixel,
        raytracePixel,
    };

    struct SslrShaderBytecodeSelection
    {
        const void* data{};
        std::size_t size{};
        SslrShaderReplacement replacement{ SslrShaderReplacement::none };
        bool replacementReady{};

        [[nodiscard]] bool targeted() const noexcept
        {
            return replacement != SslrShaderReplacement::none;
        }

        [[nodiscard]] bool replaced() const noexcept
        {
            return targeted() && replacementReady;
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

    [[nodiscard]] inline bool isStockSslrRaytracePixel(
        const diagnostics::ShaderIdentity& identity) noexcept
    {
        constexpr std::uint64_t stockHash = 0xE4DB1ED97A719E55ull;
        constexpr std::uint64_t stockSize = 68624;
        constexpr std::array<std::uint32_t, 4> stockChecksum{
            0x6DF2B232u,
            0x8530B38Cu,
            0x3A519509u,
            0xAEEE0713u,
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
        std::size_t bytecodeLength,
        std::vector<std::byte>& patchStorage) noexcept;
}

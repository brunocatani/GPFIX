#pragma once

#include "diagnostics/ShaderCatalog.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace gpfix::fixes
{
    enum class SaoShaderReplacement : std::uint8_t
    {
        none,
        rawAo,
        horizontalBlur,
    };

    struct ShaderBytecodeSelection
    {
        const void* data{};
        std::size_t size{};
        SaoShaderReplacement replacement{ SaoShaderReplacement::none };

        [[nodiscard]] bool replaced() const noexcept
        {
            return replacement != SaoShaderReplacement::none;
        }
    };

    [[nodiscard]] inline bool isStockSaoRawAo(
        const diagnostics::ShaderIdentity& identity) noexcept
    {
        constexpr std::uint64_t stockHash = 0x4A8B8CB64AC24499ull;
        constexpr std::uint64_t stockSize = 3892;
        constexpr std::array<std::uint32_t, 4> stockChecksum{
            0xE73D9A26u,
            0x0C9AFE98u,
            0xF628F975u,
            0x0E5F8AEFu,
        };
        return identity.hasDxbcHeader && identity.hash == stockHash &&
            identity.bytecodeSize == stockSize &&
            identity.dxbcChecksum == stockChecksum;
    }

    [[nodiscard]] inline bool isStockSaoBlurH(
        const diagnostics::ShaderIdentity& identity) noexcept
    {
        constexpr std::uint64_t stockHash = 0x5186B7FAB41E51CEull;
        constexpr std::uint64_t stockSize = 2324;
        constexpr std::array<std::uint32_t, 4> stockChecksum{
            0x41398F0Au,
            0x77BA0310u,
            0xAF299CBCu,
            0xE9D4C63Cu,
        };
        return identity.hasDxbcHeader && identity.hash == stockHash &&
            identity.bytecodeSize == stockSize &&
            identity.dxbcChecksum == stockChecksum;
    }

    [[nodiscard]] ShaderBytecodeSelection selectSaoComputeShader(
        const void* bytecode,
        std::size_t bytecodeLength) noexcept;

    [[nodiscard]] ShaderBytecodeSelection selectHbaoComputeShader(
        const void* bytecode,
        std::size_t bytecodeLength) noexcept;

    [[nodiscard]] ShaderBytecodeSelection selectGtaoComputeShader(
        const void* bytecode,
        std::size_t bytecodeLength) noexcept;
}

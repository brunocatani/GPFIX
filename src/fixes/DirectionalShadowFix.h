#pragma once

#include "diagnostics/ShaderCatalog.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace gpfix::fixes
{
    enum class DirectionalShadowReplacement : std::uint8_t
    {
        none,
        radialDistanceFadeDiagnostic,
    };

    struct DirectionalShadowBytecodeSelection
    {
        const void* data{};
        std::size_t size{};
        DirectionalShadowReplacement replacement{
            DirectionalShadowReplacement::none
        };
        bool replacementReady{};

        [[nodiscard]] bool targeted() const noexcept
        {
            return replacement != DirectionalShadowReplacement::none;
        }

        [[nodiscard]] bool replaced() const noexcept
        {
            return targeted() && replacementReady;
        }
    };

    [[nodiscard]] inline bool isStockDirectionalShadowPixel(
        const diagnostics::ShaderIdentity& identity) noexcept
    {
        constexpr std::uint64_t stockHash = 0xB090D8E6E0DAC43Full;
        constexpr std::uint64_t stockSize = 26152;
        constexpr std::array<std::uint32_t, 4> stockChecksum{
            0x87072812u,
            0x0C11A5D2u,
            0x37430F82u,
            0x4846C851u,
        };
        return identity.hasDxbcHeader && identity.hash == stockHash &&
            identity.bytecodeSize == stockSize &&
            identity.dxbcChecksum == stockChecksum;
    }

    [[nodiscard]] bool patchStockDirectionalShadowRadialDistanceFade(
        std::span<const std::byte> stockBytecode,
        std::vector<std::byte>& patchedBytecode) noexcept;

    [[nodiscard]] DirectionalShadowBytecodeSelection
        selectDirectionalShadowPixelShader(
            const void* bytecode,
            std::size_t bytecodeLength,
            std::vector<std::byte>& patchStorage) noexcept;
}

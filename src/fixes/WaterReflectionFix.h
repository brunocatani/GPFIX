#pragma once

#include "diagnostics/ShaderCatalog.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace gpfix::fixes
{
    enum class WaterReflectionReplacement : std::uint8_t
    {
        none,
        perEyeRaytrace,
    };

    struct WaterReflectionShaderSelection final
    {
        const void* data{};
        std::size_t size{};
        WaterReflectionReplacement replacement{
            WaterReflectionReplacement::none
        };
        bool replacementReady{};

        [[nodiscard]] bool targeted() const noexcept
        {
            return replacement != WaterReflectionReplacement::none;
        }

        [[nodiscard]] bool replaced() const noexcept
        {
            return targeted() && replacementReady;
        }
    };

    [[nodiscard]] inline bool isStockWaterReflectionPixel(
        const diagnostics::ShaderIdentity& identity) noexcept
    {
        constexpr std::uint64_t stockHash = 0xEA529A783C995AAEull;
        constexpr std::uint64_t stockSize = 8228;
        constexpr std::array<std::uint32_t, 4> stockChecksum{
            0xE6317B53u,
            0x00B124E8u,
            0x04F357A5u,
            0xF27F3D61u,
        };
        return identity.hasDxbcHeader && identity.hash == stockHash &&
            identity.bytecodeSize == stockSize &&
            identity.dxbcChecksum == stockChecksum;
    }

    [[nodiscard]] WaterReflectionShaderSelection
        selectWaterReflectionPixelShader(
            const void* bytecode,
            std::size_t bytecodeLength,
            std::vector<std::byte>& patchStorage) noexcept;
}

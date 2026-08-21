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
        closePerEyeRaytrace,
        farPerEyeRaytrace,
    };

    struct WaterReflectionShaderSelection final
    {
        const void* data{};
        std::size_t size{};
        const void* diagnosticData{};
        std::size_t diagnosticSize{};
        WaterReflectionReplacement replacement{
            WaterReflectionReplacement::none
        };
        bool replacementReady{};
        bool diagnosticReady{};

        [[nodiscard]] bool targeted() const noexcept
        {
            return replacement != WaterReflectionReplacement::none;
        }

        [[nodiscard]] bool replaced() const noexcept
        {
            return targeted() && replacementReady;
        }

        [[nodiscard]] bool diagnosticReplaced() const noexcept
        {
            return replaced() && diagnosticReady;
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

    [[nodiscard]] inline bool isStockFarWaterReflectionPixel(
        const diagnostics::ShaderIdentity& identity) noexcept
    {
        constexpr std::uint64_t stockHash = 0xC659ECB8D949D9DDull;
        constexpr std::uint64_t stockSize = 3948;
        constexpr std::array<std::uint32_t, 4> stockChecksum{
            0x7C6F9966u,
            0x7057B978u,
            0x08E8A8C6u,
            0xF7C238CFu,
        };
        return identity.hasDxbcHeader && identity.hash == stockHash &&
            identity.bytecodeSize == stockSize &&
            identity.dxbcChecksum == stockChecksum;
    }

    [[nodiscard]] WaterReflectionShaderSelection
        selectWaterReflectionPixelShader(
            const void* bytecode,
            std::size_t bytecodeLength,
            std::vector<std::byte>& patchStorage,
            std::vector<std::byte>& diagnosticStorage) noexcept;
}

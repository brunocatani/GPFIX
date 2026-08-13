#pragma once

#include "diagnostics/ShaderCatalog.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace gpfix::fixes
{
    enum class FocusShadowReplacement : std::uint8_t
    {
        none,
        sharedLightProjection,
    };

    struct FocusShadowBytecodeSelection
    {
        const void* data{};
        std::size_t size{};
        FocusShadowReplacement replacement{ FocusShadowReplacement::none };
        bool replacementReady{};

        [[nodiscard]] bool targeted() const noexcept
        {
            return replacement != FocusShadowReplacement::none;
        }

        [[nodiscard]] bool replaced() const noexcept
        {
            return targeted() && replacementReady;
        }
    };

    struct FocusShadowIdentity
    {
        std::size_t bytecodeSize{};
        std::uint64_t hash{};
        std::array<std::uint32_t, 4> checksum{};
    };

    // Both DFLight descriptor aliases in Shaders012_VR.fxp own this exact
    // bytecode identity. The complete identity avoids matching unrelated
    // DFLight permutations which also sample shadow arrays.
    inline constexpr FocusShadowIdentity kStockFocusShadowIdentity{
        19504,
        0xF4EBA56324D74051ull,
        {
            0x6C19C7D4u,
            0xFF8FE5A6u,
            0x94E7B9E2u,
            0xC02418F2u,
        },
    };

    [[nodiscard]] inline bool isStockFocusShadowPixel(
        const diagnostics::ShaderIdentity& identity) noexcept
    {
        return identity.hasDxbcHeader &&
            identity.bytecodeSize == kStockFocusShadowIdentity.bytecodeSize &&
            identity.hash == kStockFocusShadowIdentity.hash &&
            identity.dxbcChecksum == kStockFocusShadowIdentity.checksum;
    }

    [[nodiscard]] FocusShadowBytecodeSelection selectFocusShadowPixelShader(
        const void* bytecode,
        std::size_t bytecodeLength,
        std::vector<std::byte>& patchStorage) noexcept;
}

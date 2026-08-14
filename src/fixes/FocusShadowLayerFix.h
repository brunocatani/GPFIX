#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace gpfix::fixes
{
    enum class FocusShadowLayerReplacement : std::uint8_t
    {
        none,
        arrayLayerOne,
    };

    struct FocusShadowLayerBytecodeSelection
    {
        const void* data{};
        std::size_t size{};
        FocusShadowLayerReplacement replacement{
            FocusShadowLayerReplacement::none
        };
        bool replacementReady{};

        [[nodiscard]] bool targeted() const noexcept
        {
            return replacement != FocusShadowLayerReplacement::none;
        }

        [[nodiscard]] bool replaced() const noexcept
        {
            return targeted() && replacementReady;
        }
    };

    [[nodiscard]] FocusShadowLayerBytecodeSelection
        selectFocusShadowLayerPixelShader(
            const void* bytecode,
            std::size_t bytecodeLength,
            std::vector<std::byte>& patchStorage) noexcept;
}

#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace gpfix::fixes
{
    enum class FocusShadowReplacement : std::uint8_t
    {
        none,
        finiteNearDepthReconstruction,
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

    [[nodiscard]] FocusShadowBytecodeSelection selectFocusShadowPixelShader(
        const void* bytecode,
        std::size_t bytecodeLength,
        std::vector<std::byte>& patchStorage) noexcept;
}

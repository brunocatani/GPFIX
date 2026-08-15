#pragma once

#include "diagnostics/DirectionalShadowCapture.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace gpfix::fixes
{
    enum class DirectionalShadowReplacement : std::uint8_t
    {
        none,
        activeFinalCascadeCutoffDiagnostic,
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

    [[nodiscard]] bool patchStockDirectionalShadowFinalCascadeCutoff(
        std::span<const std::byte> stockBytecode,
        std::vector<std::byte>& patchedBytecode) noexcept;

    [[nodiscard]] DirectionalShadowBytecodeSelection
        selectDirectionalShadowPixelShader(
            const void* bytecode,
            std::size_t bytecodeLength,
            std::vector<std::byte>& patchStorage) noexcept;
}

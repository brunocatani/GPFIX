#pragma once

#include "diagnostics/ShaderCatalog.h"

#include <d3d11.h>

#include <array>
#include <cstdint>

namespace gpfix::diagnostics
{
    struct WaterReflectionProducerSnapshot final
    {
        std::uint64_t consumerDraws{};
        std::uint64_t producerTargetBinds{};
        std::uint64_t producerDraws{};
        ShaderIdentity pixelShader{};
        ShaderIdentity vertexShader{};
        std::uint32_t targetSlot{};
        bool targetsCaptured{};
        bool producerCaptured{};
    };

    [[nodiscard]] inline bool isStockWaterReflectionConsumer(
        const ShaderIdentity& identity) noexcept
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

    void observeWaterReflectionConsumerDraw(
        ID3D11DeviceContext* context) noexcept;
    void observeWaterReflectionRenderTargets(
        UINT renderTargetCount,
        ID3D11RenderTargetView* const* renderTargets) noexcept;
    [[nodiscard]] bool waterReflectionProducerTargetActive() noexcept;
    void observeWaterReflectionProducerDraw(
        ShaderRecord* pixelShader,
        const ShaderRecord* vertexShader) noexcept;
    [[nodiscard]] WaterReflectionProducerSnapshot
        waterReflectionProducerSnapshot() noexcept;
}

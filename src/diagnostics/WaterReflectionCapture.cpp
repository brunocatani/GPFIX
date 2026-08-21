#include "PCH.h"

#include "diagnostics/WaterReflectionCapture.h"

#include "support/Logger.h"

#include <wrl/client.h>

#include <array>
#include <atomic>
#include <mutex>

namespace gpfix::diagnostics
{
    namespace
    {
        constexpr std::array<UINT, 2> kReflectionSlots{ 9, 10 };
        constexpr UINT kExpectedWidth = 2688;
        constexpr UINT kExpectedHeight = 1440;
        constexpr DXGI_FORMAT kExpectedFormat =
            DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;

        struct CaptureState final
        {
            std::mutex resourceMutex;
            std::array<Microsoft::WRL::ComPtr<ID3D11Resource>, 2>
                targetOwners;
            std::array<std::atomic<ID3D11Resource*>, 2> targets{};
            std::atomic_bool targetsCaptured{};
            std::atomic_bool producerClaimed{};
            std::atomic_bool producerCaptured{};
            std::atomic_uint64_t consumerDraws{};
            std::atomic_uint64_t producerTargetBinds{};
            std::atomic_uint64_t producerDraws{};
            std::mutex snapshotMutex;
            ShaderIdentity pixelShader{};
            ShaderIdentity vertexShader{};
            std::uint32_t targetSlot{};
        };

        CaptureState state;
        thread_local std::int32_t activeTarget = -1;

        [[nodiscard]] bool acceptedTarget(
            ID3D11Resource* resource) noexcept
        {
            if (!resource) {
                return false;
            }
            Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
            if (FAILED(resource->QueryInterface(
                    IID_PPV_ARGS(texture.GetAddressOf()))) || !texture) {
                return false;
            }
            D3D11_TEXTURE2D_DESC description{};
            texture->GetDesc(&description);
            return description.Width == kExpectedWidth &&
                description.Height == kExpectedHeight &&
                description.ArraySize == 1 &&
                description.SampleDesc.Count == 1 &&
                description.Format == kExpectedFormat &&
                (description.BindFlags & D3D11_BIND_RENDER_TARGET) != 0 &&
                (description.BindFlags & D3D11_BIND_SHADER_RESOURCE) != 0;
        }
    }

    void observeWaterReflectionConsumerDraw(
        ID3D11DeviceContext* context) noexcept
    {
        state.consumerDraws.fetch_add(1, std::memory_order_relaxed);
        if (!context ||
            state.targetsCaptured.load(std::memory_order_acquire)) {
            return;
        }

        std::array<Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>, 2> views;
        std::array<Microsoft::WRL::ComPtr<ID3D11Resource>, 2> targets;
        for (std::size_t index = 0; index < views.size(); ++index) {
            ID3D11ShaderResourceView* rawView{};
            context->PSGetShaderResources(
                kReflectionSlots[index],
                1,
                &rawView);
            views[index].Attach(rawView);
            if (!views[index]) {
                return;
            }
            views[index]->GetResource(targets[index].GetAddressOf());
            if (!acceptedTarget(targets[index].Get())) {
                return;
            }
        }
        if (targets[0].Get() == targets[1].Get()) {
            return;
        }

        std::scoped_lock lock(state.resourceMutex);
        if (state.targetsCaptured.load(std::memory_order_relaxed)) {
            return;
        }
        state.targetOwners = targets;
        for (std::size_t index = 0; index < targets.size(); ++index) {
            state.targets[index].store(
                targets[index].Get(),
                std::memory_order_relaxed);
        }
        state.targetsCaptured.store(true, std::memory_order_release);
        logging::info(
            "Native water reflection producer trace armed: exact consumer t9/t10 are distinct 2688x1440 packed-stereo render targets.");
    }

    void observeWaterReflectionRenderTargets(
        const UINT renderTargetCount,
        ID3D11RenderTargetView* const* renderTargets) noexcept
    {
        activeTarget = -1;
        if (!renderTargets || renderTargetCount == 0 ||
            !state.targetsCaptured.load(std::memory_order_acquire) ||
            state.producerClaimed.load(std::memory_order_acquire) ||
            state.producerCaptured.load(std::memory_order_acquire)) {
            return;
        }

        const auto target9 = state.targets[0].load(std::memory_order_relaxed);
        const auto target10 = state.targets[1].load(std::memory_order_relaxed);
        for (UINT index = 0; index < renderTargetCount; ++index) {
            if (!renderTargets[index]) {
                continue;
            }
            Microsoft::WRL::ComPtr<ID3D11Resource> resource;
            renderTargets[index]->GetResource(resource.GetAddressOf());
            if (resource.Get() == target9) {
                activeTarget = 0;
                break;
            }
            if (resource.Get() == target10) {
                activeTarget = 1;
                break;
            }
        }
        if (activeTarget >= 0) {
            state.producerTargetBinds.fetch_add(
                1,
                std::memory_order_relaxed);
        }
    }

    bool waterReflectionProducerTargetActive() noexcept
    {
        return activeTarget >= 0 &&
            !state.producerClaimed.load(std::memory_order_acquire) &&
            !state.producerCaptured.load(std::memory_order_acquire);
    }

    void observeWaterReflectionProducerDraw(
        ShaderRecord* pixelShader,
        const ShaderRecord* vertexShader) noexcept
    {
        if (activeTarget < 0 || !pixelShader ||
            state.producerCaptured.load(std::memory_order_acquire)) {
            return;
        }
        state.producerDraws.fetch_add(1, std::memory_order_relaxed);

        auto expected = false;
        if (!state.producerClaimed.compare_exchange_strong(
                expected,
                true,
                std::memory_order_acq_rel)) {
            return;
        }
        pixelShader->semantic.store(
            ShaderSemantic::waterReflectionProducer,
            std::memory_order_release);
        {
            std::scoped_lock lock(state.snapshotMutex);
            state.pixelShader = pixelShader->identity;
            state.vertexShader = vertexShader ?
                vertexShader->identity : ShaderIdentity{};
            state.targetSlot = static_cast<std::uint32_t>(
                kReflectionSlots[static_cast<std::size_t>(activeTarget)]);
        }
        state.producerCaptured.store(true, std::memory_order_release);
        logging::info(
            "Native water reflection producer identified: target=t{}, PS hash={:016X}/{} bytes, VS hash={:016X}/{} bytes. The normal shader-contract reporter will publish its complete input/output contract.",
            kReflectionSlots[static_cast<std::size_t>(activeTarget)],
            pixelShader->identity.hash,
            pixelShader->identity.bytecodeSize,
            vertexShader ? vertexShader->identity.hash : 0,
            vertexShader ? vertexShader->identity.bytecodeSize : 0);
    }

    WaterReflectionProducerSnapshot
        waterReflectionProducerSnapshot() noexcept
    {
        WaterReflectionProducerSnapshot snapshot{
            .consumerDraws = state.consumerDraws.load(
                std::memory_order_relaxed),
            .producerTargetBinds = state.producerTargetBinds.load(
                std::memory_order_relaxed),
            .producerDraws = state.producerDraws.load(
                std::memory_order_relaxed),
            .targetsCaptured = state.targetsCaptured.load(
                std::memory_order_acquire),
            .producerCaptured = state.producerCaptured.load(
                std::memory_order_acquire),
        };
        std::scoped_lock lock(state.snapshotMutex);
        snapshot.pixelShader = state.pixelShader;
        snapshot.vertexShader = state.vertexShader;
        snapshot.targetSlot = state.targetSlot;
        return snapshot;
    }
}

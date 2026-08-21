#include "PCH.h"

#include "fixes/WaterReflectionResources.h"

#include "fixes/SslrWorldRadiance.h"
#include "support/Logger.h"

#include <d3d11.h>
#include <wrl/client.h>

#include <atomic>

namespace gpfix::fixes
{
    namespace
    {
        using Microsoft::WRL::ComPtr;

        constexpr UINT kSceneColorSlot = 1;
        constexpr UINT kSceneDepthSlot = 7;
        constexpr UINT kSceneSamplerSlot = 1;

        std::atomic_flag firstBindingLogged = ATOMIC_FLAG_INIT;
        std::atomic_flag firstUnavailableLogged = ATOMIC_FLAG_INIT;

        [[nodiscard]] DXGI_FORMAT depthShaderFormat(
            const DXGI_FORMAT depthFormat) noexcept
        {
            switch (depthFormat) {
            case DXGI_FORMAT_D16_UNORM:
                return DXGI_FORMAT_R16_UNORM;
            case DXGI_FORMAT_D24_UNORM_S8_UINT:
                return DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
            case DXGI_FORMAT_D32_FLOAT:
                return DXGI_FORMAT_R32_FLOAT;
            case DXGI_FORMAT_D32_FLOAT_S8X24_UINT:
                return DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS;
            default:
                return DXGI_FORMAT_UNKNOWN;
            }
        }

        class FarWaterResourceCache final
        {
        public:
            [[nodiscard]] bool resolve(
                ID3D11DeviceContext* context,
                ID3D11ShaderResourceView*& depth,
                ID3D11SamplerState*& sampler) noexcept
            {
                depth = nullptr;
                sampler = nullptr;
                if (!context) {
                    return false;
                }

                ComPtr<ID3D11Device> device;
                context->GetDevice(device.ReleaseAndGetAddressOf());
                if (!device) {
                    return false;
                }
                if (device_.Get() != device.Get()) {
                    device_ = device;
                    depthResource_.Reset();
                    depthView_.Reset();
                    sampler_.Reset();
                }
                if (!sampler_) {
                    D3D11_SAMPLER_DESC description{};
                    description.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
                    description.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
                    description.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
                    description.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
                    description.MaxAnisotropy = 1;
                    description.ComparisonFunc = D3D11_COMPARISON_NEVER;
                    description.MinLOD = 0.0f;
                    description.MaxLOD = D3D11_FLOAT32_MAX;
                    if (FAILED(device_->CreateSamplerState(
                            &description,
                            sampler_.ReleaseAndGetAddressOf()))) {
                        return false;
                    }
                }

                ComPtr<ID3D11DepthStencilView> depthTarget;
                context->OMGetRenderTargets(
                    0,
                    nullptr,
                    depthTarget.ReleaseAndGetAddressOf());
                if (!depthTarget) {
                    return false;
                }
                D3D11_DEPTH_STENCIL_VIEW_DESC depthTargetDescription{};
                depthTarget->GetDesc(&depthTargetDescription);
                const auto shaderFormat = depthShaderFormat(
                    depthTargetDescription.Format);
                if (shaderFormat == DXGI_FORMAT_UNKNOWN ||
                    depthTargetDescription.ViewDimension !=
                        D3D11_DSV_DIMENSION_TEXTURE2D ||
                    (depthTargetDescription.Flags &
                     D3D11_DSV_READ_ONLY_DEPTH) == 0) {
                    return false;
                }

                ComPtr<ID3D11Resource> resource;
                depthTarget->GetResource(
                    resource.ReleaseAndGetAddressOf());
                ComPtr<ID3D11Texture2D> texture;
                if (!resource || FAILED(resource.As(&texture)) || !texture) {
                    return false;
                }
                D3D11_TEXTURE2D_DESC textureDescription{};
                texture->GetDesc(&textureDescription);
                if (textureDescription.ArraySize != 1 ||
                    textureDescription.SampleDesc.Count != 1 ||
                    textureDescription.Width < 2 ||
                    (textureDescription.Width & 1U) != 0 ||
                    textureDescription.Height == 0 ||
                    (textureDescription.BindFlags &
                     D3D11_BIND_SHADER_RESOURCE) == 0) {
                    return false;
                }

                if (depthResource_.Get() != resource.Get()) {
                    D3D11_SHADER_RESOURCE_VIEW_DESC description{};
                    description.Format = shaderFormat;
                    description.ViewDimension =
                        D3D11_SRV_DIMENSION_TEXTURE2D;
                    description.Texture2D.MostDetailedMip =
                        depthTargetDescription.Texture2D.MipSlice;
                    description.Texture2D.MipLevels = 1;
                    ComPtr<ID3D11ShaderResourceView> candidate;
                    if (FAILED(device_->CreateShaderResourceView(
                            resource.Get(),
                            &description,
                            candidate.ReleaseAndGetAddressOf())) ||
                        !candidate) {
                        return false;
                    }
                    depthResource_ = resource;
                    depthView_ = candidate;
                }
                depth = depthView_.Get();
                sampler = sampler_.Get();
                return depth && sampler;
            }

        private:
            ComPtr<ID3D11Device> device_;
            ComPtr<ID3D11Resource> depthResource_;
            ComPtr<ID3D11ShaderResourceView> depthView_;
            ComPtr<ID3D11SamplerState> sampler_;
        };

        [[nodiscard]] FarWaterResourceCache& resourceCache() noexcept
        {
            thread_local FarWaterResourceCache cache;
            return cache;
        }

        void logUnavailableOnce() noexcept
        {
            if (!firstUnavailableLogged.test_and_set(
                    std::memory_order_relaxed)) {
                logging::warn(
                    "Far-water reflection resources were unavailable; the corrected shader returned its stable no-hit base for this draw.");
            }
        }
    }

    ScopedFarWaterReflectionResources::ScopedFarWaterReflectionResources(
        ID3D11DeviceContext* context,
        const bool enabled) noexcept
    {
        if (!enabled || !context) {
            return;
        }

        ComPtr<ID3D11ShaderResourceView> sceneColor;
        ID3D11ShaderResourceView* acquiredColor{};
        if (!acquireSslrSourceRadiance(context, &acquiredColor)) {
            logUnavailableOnce();
            return;
        }
        sceneColor.Attach(acquiredColor);
        ID3D11ShaderResourceView* sceneDepth{};
        ID3D11SamplerState* sceneSampler{};
        if (!resourceCache().resolve(
                context,
                sceneDepth,
                sceneSampler)) {
            logUnavailableOnce();
            return;
        }

        context->PSGetShaderResources(
            kSceneColorSlot,
            1,
            &originalColor_);
        context->PSGetShaderResources(
            kSceneDepthSlot,
            1,
            &originalDepth_);
        context->PSGetSamplers(
            kSceneSamplerSlot,
            1,
            &originalSampler_);
        auto* color = sceneColor.Get();
        context->PSSetShaderResources(kSceneColorSlot, 1, &color);
        context->PSSetShaderResources(kSceneDepthSlot, 1, &sceneDepth);
        context->PSSetSamplers(kSceneSamplerSlot, 1, &sceneSampler);
        context_ = context;
        applied_ = true;
        if (!firstBindingLogged.test_and_set(std::memory_order_relaxed)) {
            logging::info(
                "Far-water reflection resources bound: latest reflection-free scene radiance, current read-only stereo depth, and private clamp sampler; all native slots restore after each draw.");
        }
    }

    ScopedFarWaterReflectionResources::~ScopedFarWaterReflectionResources()
        noexcept
    {
        if (!applied_ || !context_) {
            return;
        }
        context_->PSSetShaderResources(
            kSceneColorSlot,
            1,
            &originalColor_);
        context_->PSSetShaderResources(
            kSceneDepthSlot,
            1,
            &originalDepth_);
        context_->PSSetSamplers(
            kSceneSamplerSlot,
            1,
            &originalSampler_);
        if (originalColor_) {
            originalColor_->Release();
        }
        if (originalDepth_) {
            originalDepth_->Release();
        }
        if (originalSampler_) {
            originalSampler_->Release();
        }
    }
}

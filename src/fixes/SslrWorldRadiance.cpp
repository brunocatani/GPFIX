#include "PCH.h"

#include "fixes/SslrWorldRadiance.h"

#include "gpfix_sslr_world_radiance_cs.h"
#include "render/ComputeStateScope.h"
#include "runtime/VisualFeatureController.h"
#include "support/Logger.h"

#include <algorithm>
#include <array>
#include <utility>

namespace gpfix::fixes
{
    namespace
    {
        using Microsoft::WRL::ComPtr;

        constexpr std::uint32_t kCubeExtent = 128;
        constexpr UINT kThreadGroupExtent = 8;
        constexpr UINT kMinimumSceneConstantRows = 71;
        constexpr float kHistoryDecay = 0.995f;
        constexpr float kVisibleDirectionHistoryBlend = 0.85f;

        struct Cube final
        {
            ComPtr<ID3D11Texture2D> texture;
            ComPtr<ID3D11ShaderResourceView> shaderResource;
            ComPtr<ID3D11UnorderedAccessView> unorderedAccess;
        };

        struct CubePair final
        {
            Cube radiance;
            Cube validity;
        };

        struct UpdateConstants final
        {
            std::uint32_t sourceWidth{};
            std::uint32_t sourceHeight{};
            std::uint32_t targetExtent{};
            std::uint32_t historyAvailable{};
            float historyDecay{};
            float historyBlend{};
            std::array<std::uint32_t, 2> reserved{};
        };

        static_assert(sizeof(UpdateConstants) == 32);

        struct Resources final
        {
            ComPtr<ID3D11Device> device;
            ComPtr<ID3D11ComputeShader> updateShader;
            ComPtr<ID3D11SamplerState> sampler;
            ComPtr<ID3D11Buffer> constants;
            std::array<CubePair, 2> cubes;
        };

        [[nodiscard]] bool sameDevice(
            ID3D11DeviceChild* child,
            ID3D11Device* expected) noexcept
        {
            if (!child || !expected) {
                return false;
            }
            ComPtr<ID3D11Device> device;
            child->GetDevice(&device);
            return device.Get() == expected;
        }

        [[nodiscard]] bool createCube(
            ID3D11Device* device,
            DXGI_FORMAT format,
            Cube& cube) noexcept
        {
            D3D11_TEXTURE2D_DESC textureDescription{};
            textureDescription.Width = kCubeExtent;
            textureDescription.Height = kCubeExtent;
            textureDescription.MipLevels = 1;
            textureDescription.ArraySize = 6;
            textureDescription.Format = format;
            textureDescription.SampleDesc.Count = 1;
            textureDescription.Usage = D3D11_USAGE_DEFAULT;
            textureDescription.BindFlags = D3D11_BIND_SHADER_RESOURCE |
                D3D11_BIND_UNORDERED_ACCESS;
            textureDescription.MiscFlags = D3D11_RESOURCE_MISC_TEXTURECUBE;
            if (FAILED(device->CreateTexture2D(
                    &textureDescription,
                    nullptr,
                    &cube.texture))) {
                return false;
            }

            D3D11_SHADER_RESOURCE_VIEW_DESC resourceDescription{};
            resourceDescription.Format = format;
            resourceDescription.ViewDimension =
                D3D11_SRV_DIMENSION_TEXTURECUBE;
            resourceDescription.TextureCube.MostDetailedMip = 0;
            resourceDescription.TextureCube.MipLevels = 1;
            if (FAILED(device->CreateShaderResourceView(
                    cube.texture.Get(),
                    &resourceDescription,
                    &cube.shaderResource))) {
                return false;
            }

            D3D11_UNORDERED_ACCESS_VIEW_DESC outputDescription{};
            outputDescription.Format = format;
            outputDescription.ViewDimension =
                D3D11_UAV_DIMENSION_TEXTURE2DARRAY;
            outputDescription.Texture2DArray.MipSlice = 0;
            outputDescription.Texture2DArray.FirstArraySlice = 0;
            outputDescription.Texture2DArray.ArraySize = 6;
            return SUCCEEDED(device->CreateUnorderedAccessView(
                cube.texture.Get(),
                &outputDescription,
                &cube.unorderedAccess));
        }

        [[nodiscard]] bool createResources(
            ID3D11Device* device,
            ID3D11DeviceContext* context,
            Resources& resources) noexcept
        {
            if (!device || !context) {
                return false;
            }
            Resources candidate;
            candidate.device = device;
            if (FAILED(device->CreateComputeShader(
                    gpfix_sslr_world_radiance_cs,
                    sizeof(gpfix_sslr_world_radiance_cs),
                    nullptr,
                    &candidate.updateShader))) {
                return false;
            }

            D3D11_SAMPLER_DESC samplerDescription{};
            samplerDescription.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
            samplerDescription.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
            samplerDescription.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
            samplerDescription.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
            samplerDescription.MaxAnisotropy = 1;
            samplerDescription.ComparisonFunc = D3D11_COMPARISON_NEVER;
            samplerDescription.MinLOD = 0.0f;
            samplerDescription.MaxLOD = D3D11_FLOAT32_MAX;
            if (FAILED(device->CreateSamplerState(
                    &samplerDescription,
                    &candidate.sampler))) {
                return false;
            }

            D3D11_BUFFER_DESC bufferDescription{};
            bufferDescription.ByteWidth = sizeof(UpdateConstants);
            bufferDescription.Usage = D3D11_USAGE_DEFAULT;
            bufferDescription.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
            if (FAILED(device->CreateBuffer(
                    &bufferDescription,
                    nullptr,
                    &candidate.constants))) {
                return false;
            }

            for (auto& pair : candidate.cubes) {
                if (!createCube(
                        device,
                        DXGI_FORMAT_R16G16B16A16_FLOAT,
                        pair.radiance) ||
                    !createCube(
                        device,
                        DXGI_FORMAT_R32_FLOAT,
                        pair.validity)) {
                    return false;
                }
                constexpr std::array<float, 4> clear{};
                context->ClearUnorderedAccessViewFloat(
                    pair.radiance.unorderedAccess.Get(),
                    clear.data());
                context->ClearUnorderedAccessViewFloat(
                    pair.validity.unorderedAccess.Get(),
                    clear.data());
            }
            resources = std::move(candidate);
            return true;
        }

        [[nodiscard]] bool textureDescription(
            ID3D11ShaderResourceView* view,
            D3D11_SHADER_RESOURCE_VIEW_DESC& viewDescription,
            D3D11_TEXTURE2D_DESC& textureDescription) noexcept
        {
            if (!view) {
                return false;
            }
            view->GetDesc(&viewDescription);
            ComPtr<ID3D11Resource> resource;
            view->GetResource(&resource);
            ComPtr<ID3D11Texture2D> texture;
            if (!resource || FAILED(resource.As(&texture)) || !texture) {
                return false;
            }
            texture->GetDesc(&textureDescription);
            return true;
        }

        class WorldRadianceService final
        {
        public:
            [[nodiscard]] bool initialize(
                ID3D11Device* device,
                ID3D11DeviceContext* context) noexcept
            {
                if (resources_.device.Get() == device && initialized_) {
                    return true;
                }
                Resources candidate;
                if (!createResources(device, context, candidate)) {
                    recordRejectedUpdate("resource initialization");
                    return false;
                }
                resources_ = std::move(candidate);
                frontIndex_ = 0;
                historyAvailable_ = false;
                suiteStateKnown_ = false;
                suiteEnabled_ = false;
                updates_ = 0;
                rejectedUpdates_ = 0;
                firstPublicationLogged_ = false;
                firstRejectedUpdateLogged_ = false;
                initialized_ = true;
                return true;
            }

            [[nodiscard]] bool initialized() const noexcept
            {
                return initialized_;
            }

            [[nodiscard]] ID3D11ShaderResourceView* radiance() const noexcept
            {
                return initialized_ ?
                    resources_.cubes[frontIndex_]
                        .radiance.shaderResource.Get() :
                    nullptr;
            }

            [[nodiscard]] ID3D11ShaderResourceView* validity() const noexcept
            {
                return initialized_ ?
                    resources_.cubes[frontIndex_]
                        .validity.shaderResource.Get() :
                    nullptr;
            }

            [[nodiscard]] ID3D11SamplerState* sampler() const noexcept
            {
                return resources_.sampler.Get();
            }

            [[nodiscard]] bool applySuiteState(
                ID3D11DeviceContext* context,
                const bool enabled) noexcept
            {
                if (!initialized_ || !context ||
                    !sameDevice(context, resources_.device.Get())) {
                    return false;
                }
                if (suiteStateKnown_ && suiteEnabled_ == enabled) {
                    return enabled;
                }

                suiteStateKnown_ = true;
                suiteEnabled_ = enabled;
                frontIndex_ = 0;
                historyAvailable_ = false;
                firstPublicationLogged_ = false;
                constexpr std::array<float, 4> clear{};
                for (auto& pair : resources_.cubes) {
                    context->ClearUnorderedAccessViewFloat(
                        pair.radiance.unorderedAccess.Get(),
                        clear.data());
                    context->ClearUnorderedAccessViewFloat(
                        pair.validity.unorderedAccess.Get(),
                        clear.data());
                }
                logging::info(
                    "SSLR full-suite hot A/B applied: enabled={}; private world-radiance history was reset on the render thread.",
                    enabled);
                return enabled;
            }

            void update(
                ID3D11DeviceContext* context,
                ID3D11ShaderResourceView* sourceRadiance,
                ID3D11ShaderResourceView* sourceDepth,
                ID3D11Buffer* sceneConstants) noexcept
            {
                D3D11_TEXTURE2D_DESC radianceDescription{};
                if (!validateInputs(
                        context,
                        sourceRadiance,
                        sourceDepth,
                        sceneConstants,
                        radianceDescription)) {
                    recordRejectedUpdate("source or camera contract");
                    return;
                }

                render::ScopedComputeState restore(
                    context,
                    {
                        .firstShaderResource = 0,
                        .shaderResourceCount = 4,
                        .firstUnorderedAccess = 0,
                        .unorderedAccessCount = 2,
                        .firstSampler = 0,
                        .samplerCount = 1,
                        .firstConstantBuffer = 11,
                        .constantBufferCount = 2,
                    });
                if (!restore.captured()) {
                    recordRejectedUpdate("compute-state capture");
                    return;
                }

                const auto backIndex = 1u - frontIndex_;
                std::array<ID3D11ShaderResourceView*, 4> sources{
                    sourceRadiance,
                    sourceDepth,
                    historyAvailable_ ? radiance() : nullptr,
                    historyAvailable_ ? validity() : nullptr,
                };
                std::array<ID3D11UnorderedAccessView*, 2> outputs{
                    resources_.cubes[backIndex]
                        .radiance.unorderedAccess.Get(),
                    resources_.cubes[backIndex]
                        .validity.unorderedAccess.Get(),
                };
                const UpdateConstants constants{
                    radianceDescription.Width,
                    radianceDescription.Height,
                    kCubeExtent,
                    historyAvailable_ ? 1u : 0u,
                    kHistoryDecay,
                    kVisibleDirectionHistoryBlend,
                    {},
                };
                context->UpdateSubresource(
                    resources_.constants.Get(),
                    0,
                    nullptr,
                    &constants,
                    0,
                    0);
                auto* sampler = resources_.sampler.Get();
                std::array<ID3D11Buffer*, 2> constantBuffers{
                    resources_.constants.Get(),
                    sceneConstants,
                };
                context->CSSetShader(
                    resources_.updateShader.Get(),
                    nullptr,
                    0);
                context->CSSetShaderResources(
                    0,
                    static_cast<UINT>(sources.size()),
                    sources.data());
                context->CSSetUnorderedAccessViews(
                    0,
                    static_cast<UINT>(outputs.size()),
                    outputs.data(),
                    nullptr);
                context->CSSetSamplers(0, 1, &sampler);
                context->CSSetConstantBuffers(
                    11,
                    static_cast<UINT>(constantBuffers.size()),
                    constantBuffers.data());
                context->Dispatch(
                    (kCubeExtent + kThreadGroupExtent - 1) /
                        kThreadGroupExtent,
                    (kCubeExtent + kThreadGroupExtent - 1) /
                        kThreadGroupExtent,
                    6);

                std::array<ID3D11UnorderedAccessView*, 2> nullOutputs{};
                std::array<ID3D11ShaderResourceView*, 4> nullSources{};
                context->CSSetUnorderedAccessViews(
                    0,
                    static_cast<UINT>(nullOutputs.size()),
                    nullOutputs.data(),
                    nullptr);
                context->CSSetShaderResources(
                    0,
                    static_cast<UINT>(nullSources.size()),
                    nullSources.data());
                if (!restore.restore()) {
                    recordRejectedUpdate("compute-state restoration");
                    return;
                }

                frontIndex_ = backIndex;
                historyAvailable_ = true;
                ++updates_;
                if (!firstPublicationLogged_) {
                    firstPublicationLogged_ = true;
                    logging::info(
                        "SSLR world-direction radiance history published its first 128x128x6 stereo cube; current SSLR now transitions to directionally valid world history before raw screen coverage collapses.");
                }
            }

        private:
            void recordRejectedUpdate(const char* reason) noexcept
            {
                ++rejectedUpdates_;
                if (!firstRejectedUpdateLogged_) {
                    firstRejectedUpdateLogged_ = true;
                    logging::warn(
                        "SSLR world-direction radiance update rejected its first transaction at '{}'; the previous cube remains selected and current-eye SSLR remains available.",
                        reason ? reason : "unknown");
                }
            }

            [[nodiscard]] bool validateInputs(
                ID3D11DeviceContext* context,
                ID3D11ShaderResourceView* sourceRadiance,
                ID3D11ShaderResourceView* sourceDepth,
                ID3D11Buffer* sceneConstants,
                D3D11_TEXTURE2D_DESC& radianceDescription) const noexcept
            {
                if (!initialized_ || !context || !resources_.device ||
                    !sameDevice(context, resources_.device.Get()) ||
                    !sameDevice(sourceRadiance, resources_.device.Get()) ||
                    !sameDevice(sourceDepth, resources_.device.Get()) ||
                    !sameDevice(sceneConstants, resources_.device.Get())) {
                    return false;
                }

                D3D11_SHADER_RESOURCE_VIEW_DESC radianceView{};
                if (!textureDescription(
                        sourceRadiance,
                        radianceView,
                        radianceDescription) ||
                    radianceView.ViewDimension !=
                        D3D11_SRV_DIMENSION_TEXTURE2D ||
                    radianceView.Format != DXGI_FORMAT_R11G11B10_FLOAT ||
                    radianceDescription.Format !=
                        DXGI_FORMAT_R11G11B10_FLOAT ||
                    radianceDescription.ArraySize != 1 ||
                    radianceDescription.SampleDesc.Count != 1 ||
                    radianceDescription.Width < 2 ||
                    radianceDescription.Height == 0 ||
                    (radianceDescription.Width & 1u) != 0) {
                    return false;
                }

                D3D11_SHADER_RESOURCE_VIEW_DESC depthView{};
                D3D11_TEXTURE2D_DESC depthDescription{};
                if (!textureDescription(
                        sourceDepth,
                        depthView,
                        depthDescription) ||
                    depthView.ViewDimension !=
                        D3D11_SRV_DIMENSION_TEXTURE2D ||
                    depthView.Format != DXGI_FORMAT_R32_FLOAT ||
                    depthDescription.Format != DXGI_FORMAT_R32_FLOAT ||
                    depthDescription.Width != radianceDescription.Width ||
                    depthDescription.Height != radianceDescription.Height ||
                    depthDescription.ArraySize != 1 ||
                    depthDescription.SampleDesc.Count != 1) {
                    return false;
                }

                D3D11_BUFFER_DESC constantDescription{};
                sceneConstants->GetDesc(&constantDescription);
                return constantDescription.ByteWidth >=
                        kMinimumSceneConstantRows * 16u &&
                    (constantDescription.BindFlags &
                        D3D11_BIND_CONSTANT_BUFFER) != 0;
            }

            Resources resources_{};
            std::uint32_t frontIndex_{};
            std::uint64_t updates_{};
            std::uint64_t rejectedUpdates_{};
            bool initialized_{};
            bool historyAvailable_{};
            bool suiteStateKnown_{};
            bool suiteEnabled_{};
            bool firstPublicationLogged_{};
            bool firstRejectedUpdateLogged_{};
        };

        [[nodiscard]] WorldRadianceService& service() noexcept
        {
            // Retain the D3D11 service until ExitProcess. COM release order
            // must not depend on unrelated static destructors.
            static auto* instance = new WorldRadianceService();
            return *instance;
        }
    }

    bool initializeSslrWorldRadiance(
        ID3D11Device* device,
        ID3D11DeviceContext* context) noexcept
    {
        const auto initialized = service().initialize(device, context);
        if (initialized) {
            logging::info(
                "Initialized standalone GPFIX SSLR world-direction history: two private R16G16B16A16_FLOAT/R32_FLOAT 128x128x6 cube pairs, exact draw binding, and bounded stereo update.");
        } else {
            logging::critical(
                "Standalone SSLR world-direction history initialization failed closed; current-eye SSLR remains available without private history.");
        }
        return initialized;
    }

    ScopedSslrWorldRadianceDraw::ScopedSslrWorldRadianceDraw(
        ID3D11DeviceContext* context,
        bool exactSslrRaytrace) noexcept :
        context_(context)
    {
        auto& history = service();
        if (!context_ || !exactSslrRaytrace || !history.initialized() ||
            !history.applySuiteState(
                context_,
                runtime::sslrFullFixEnabled())) {
            return;
        }

        ID3D11ShaderResourceView* sourceDepth{};
        ID3D11ShaderResourceView* sourceRadiance{};
        ID3D11Buffer* sceneConstants{};
        context_->PSGetShaderResources(0, 1, &sourceDepth);
        context_->PSGetShaderResources(3, 1, &sourceRadiance);
        context_->PSGetConstantBuffers(12, 1, &sceneConstants);
        sourceDepth_.Attach(sourceDepth);
        sourceRadiance_.Attach(sourceRadiance);
        sceneConstants_.Attach(sceneConstants);

        context_->PSGetShaderResources(
            4,
            static_cast<UINT>(previousResources_.size()),
            previousResources_.data());
        context_->PSGetSamplers(4, 1, &previousSampler_);
        std::array<ID3D11ShaderResourceView*, 2> worldResources{
            history.radiance(),
            history.validity(),
        };
        auto* worldSampler = history.sampler();
        context_->PSSetShaderResources(
            4,
            static_cast<UINT>(worldResources.size()),
            worldResources.data());
        context_->PSSetSamplers(4, 1, &worldSampler);
        active_ = true;
    }

    ScopedSslrWorldRadianceDraw::~ScopedSslrWorldRadianceDraw()
    {
        restorePixelState();
    }

    void ScopedSslrWorldRadianceDraw::finish() noexcept
    {
        if (!active_ || !context_) {
            return;
        }
        restorePixelState();
        service().update(
            context_,
            sourceRadiance_.Get(),
            sourceDepth_.Get(),
            sceneConstants_.Get());
        active_ = false;
    }

    void ScopedSslrWorldRadianceDraw::restorePixelState() noexcept
    {
        if (!active_ || restored_ || !context_) {
            return;
        }
        context_->PSSetShaderResources(
            4,
            static_cast<UINT>(previousResources_.size()),
            previousResources_.data());
        context_->PSSetSamplers(4, 1, &previousSampler_);
        for (auto*& resource : previousResources_) {
            if (resource) {
                resource->Release();
                resource = nullptr;
            }
        }
        if (previousSampler_) {
            previousSampler_->Release();
            previousSampler_ = nullptr;
        }
        restored_ = true;
    }
}

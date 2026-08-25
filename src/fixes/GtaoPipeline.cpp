#include "PCH.h"

#include "fixes/GtaoPipeline.h"

#include "gpfix_gtao_denoise_h_cs.h"
#include "gpfix_gtao_denoise_v_cs.h"
#include "gpfix_gtao_downsample_cs.h"
#include "gpfix_gtao_evaluate_cs.h"
#include "gpfix_gtao_pack_cs.h"
#include "gpfix_gtao_stereo_sync_cs.h"
#include "gpfix_gtao_temporal_cs.h"
#include "render/ComputeStateScope.h"
#include "support/Logger.h"

#include <wrl/client.h>

#include <array>
#include <atomic>
#include <cmath>
#include <cstring>

namespace gpfix::fixes
{
    namespace
    {
        using Microsoft::WRL::ComPtr;

        struct Float4 final
        {
            float x{};
            float y{};
            float z{};
            float w{};
        };

        using Matrix4 = std::array<Float4, 4>;

        struct Fo4VrFrameBuffer final
        {
            Matrix4 view;
            std::array<Matrix4, 2> projection;
            std::array<Matrix4, 2> viewProjection;
            Matrix4 inverseView;
            std::array<Matrix4, 2> inverseViewProjection;
            std::array<Matrix4, 2> inverseProjection;
            std::array<Matrix4, 2> unknown;
            Float4 projectionParameters;
            Float4 timeParameters;
            Float4 screenParameters;
            std::array<Matrix4, 2> previousViewProjectionUnjittered;
            Float4 positionAdjustLeft;
            Float4 previousPositionAdjustLeft;
            Float4 positionAdjustRight;
            Float4 previousPositionAdjustRight;
            std::array<Matrix4, 2> viewProjectionUnjittered;
            std::array<Float4, 6> fog;
        };

        static_assert(offsetof(Fo4VrFrameBuffer, projection) == 0x40);
        static_assert(offsetof(Fo4VrFrameBuffer, inverseView) == 0x140);
        static_assert(offsetof(Fo4VrFrameBuffer, projectionParameters) == 0x300);
        static_assert(offsetof(
                          Fo4VrFrameBuffer,
                          previousViewProjectionUnjittered) == 0x330);
        static_assert(offsetof(Fo4VrFrameBuffer, positionAdjustLeft) == 0x3B0);
        static_assert(offsetof(
                          Fo4VrFrameBuffer,
                          viewProjectionUnjittered) == 0x3F0);
        static_assert(sizeof(Fo4VrFrameBuffer) == 0x4D0);

        struct alignas(16) PipelineConstants final
        {
            Float4 fullExtent;
            Float4 halfExtent;
            std::array<Matrix4, 2> currentViewProjection;
            std::array<Matrix4, 2> previousViewProjection;
            Matrix4 inverseView;
            std::array<Float4, 2> currentPositionAdjust;
            std::array<Float4, 2> previousPositionAdjust;
            Float4 pipelineInfo;
        };
        static_assert(sizeof(PipelineConstants) % 16 == 0);

        struct CameraMap final
        {
            ID3D11Resource* resource{};
            UINT subresource{};
            const void* data{};
            bool pending{};
        };

        struct TextureViews final
        {
            ComPtr<ID3D11Texture2D> texture;
            ComPtr<ID3D11ShaderResourceView> srv;
            ComPtr<ID3D11UnorderedAccessView> uav;

            void reset() noexcept
            {
                uav.Reset();
                srv.Reset();
                texture.Reset();
            }
        };

        thread_local CameraMap pendingCameraMap{};

        [[nodiscard]] bool finiteFloat4(const Float4& value) noexcept
        {
            return std::isfinite(value.x) && std::isfinite(value.y) &&
                std::isfinite(value.z) && std::isfinite(value.w);
        }

        [[nodiscard]] bool finiteMatrix(const Matrix4& matrix) noexcept
        {
            return std::ranges::all_of(matrix, finiteFloat4);
        }

        [[nodiscard]] bool validCameraFrame(
            const Fo4VrFrameBuffer& frame) noexcept
        {
            return finiteMatrix(frame.inverseView) &&
                finiteMatrix(frame.viewProjectionUnjittered[0]) &&
                finiteMatrix(frame.viewProjectionUnjittered[1]) &&
                finiteMatrix(frame.previousViewProjectionUnjittered[0]) &&
                finiteMatrix(frame.previousViewProjectionUnjittered[1]) &&
                finiteFloat4(frame.positionAdjustLeft) &&
                finiteFloat4(frame.positionAdjustRight) &&
                finiteFloat4(frame.previousPositionAdjustLeft) &&
                finiteFloat4(frame.previousPositionAdjustRight) &&
                finiteFloat4(frame.projectionParameters) &&
                std::abs(frame.viewProjectionUnjittered[0][3].w) < 1.0e6F &&
                std::abs(frame.viewProjectionUnjittered[1][3].w) < 1.0e6F;
        }

        [[nodiscard]] bool textureFromView(
            ID3D11View* view,
            ComPtr<ID3D11Texture2D>& texture,
            D3D11_TEXTURE2D_DESC& description) noexcept
        {
            if (!view) {
                return false;
            }
            ComPtr<ID3D11Resource> resource;
            view->GetResource(resource.ReleaseAndGetAddressOf());
            if (!resource) {
                return false;
            }
            D3D11_RESOURCE_DIMENSION dimension{};
            resource->GetType(&dimension);
            if (dimension != D3D11_RESOURCE_DIMENSION_TEXTURE2D ||
                FAILED(resource.As(&texture)) || !texture) {
                return false;
            }
            texture->GetDesc(&description);
            return true;
        }

        class StandaloneGtao final
        {
        public:
            void observeCameraBinding(ID3D11DeviceContext* context) noexcept
            {
                if (!context) {
                    return;
                }
                ID3D11Buffer* rawBuffer{};
                context->PSGetConstantBuffers(12, 1, &rawBuffer);
                ComPtr<ID3D11Buffer> buffer;
                buffer.Attach(rawBuffer);
                if (!buffer) {
                    return;
                }
                D3D11_BUFFER_DESC description{};
                buffer->GetDesc(&description);
                if ((description.BindFlags & D3D11_BIND_CONSTANT_BUFFER) == 0 ||
                    description.ByteWidth < sizeof(Fo4VrFrameBuffer) ||
                    description.ByteWidth >
                        D3D11_REQ_CONSTANT_BUFFER_ELEMENT_COUNT * 16u) {
                    return;
                }
                auto* expected = cameraBufferIdentity_.load(
                    std::memory_order_acquire);
                if (expected == buffer.Get()) {
                    return;
                }
                cameraBuffer_ = buffer;
                cameraBufferIdentity_.store(
                    buffer.Get(), std::memory_order_release);
                logging::info(
                    "Qualified FO4VR stereo camera b12 for standalone GTAO: resource={}, bytes={}; future mapped uploads own temporal and stereo matrices.",
                    static_cast<void*>(buffer.Get()),
                    description.ByteWidth);
            }

            void observeMap(
                ID3D11Resource* resource,
                UINT subresource,
                D3D11_MAP mapType,
                const D3D11_MAPPED_SUBRESOURCE& mapped) noexcept
            {
                pendingCameraMap = {};
                if (!resource || !mapped.pData ||
                    (mapType != D3D11_MAP_WRITE &&
                     mapType != D3D11_MAP_WRITE_DISCARD &&
                     mapType != D3D11_MAP_WRITE_NO_OVERWRITE) ||
                    resource != cameraBufferIdentity_.load(
                        std::memory_order_acquire)) {
                    return;
                }
                pendingCameraMap = {
                    .resource = resource,
                    .subresource = subresource,
                    .data = mapped.pData,
                    .pending = true,
                };
            }

            void observeUnmap(
                ID3D11Resource* resource,
                UINT subresource) noexcept
            {
                if (!pendingCameraMap.pending ||
                    pendingCameraMap.resource != resource ||
                    pendingCameraMap.subresource != subresource ||
                    !pendingCameraMap.data) {
                    return;
                }
                Fo4VrFrameBuffer candidate{};
                std::memcpy(
                    &candidate,
                    pendingCameraMap.data,
                    sizeof(candidate));
                pendingCameraMap = {};
                if (!validCameraFrame(candidate)) {
                    return;
                }
                cameraFrame_ = candidate;
                cameraValid_ = true;
                ++cameraGeneration_;
                cameraFrames_.fetch_add(1, std::memory_order_relaxed);
                if (!cameraQualified_.exchange(
                        true, std::memory_order_acq_rel)) {
                    logging::info(
                        "Captured the first validated FO4VR two-eye camera frame for standalone GTAO; current/previous matrices and position adjustments are available.");
                }
            }

            [[nodiscard]] bool execute(
                ID3D11DeviceContext* context,
                UINT engineDispatchX,
                UINT engineDispatchY,
                UINT engineDispatchZ) noexcept
            {
                if (!context || engineDispatchX == 0 ||
                    engineDispatchY == 0 || engineDispatchZ != 1 ||
                    !cameraValid_) {
                    fallback("camera frame or dispatch contract unavailable");
                    return false;
                }

                ComPtr<ID3D11Buffer> engineConstants;
                ComPtr<ID3D11ShaderResourceView> engineDepth;
                ComPtr<ID3D11ShaderResourceView> engineNormals;
                ComPtr<ID3D11ShaderResourceView> engineMotion;
                ComPtr<ID3D11UnorderedAccessView> engineOutput;
                ComPtr<ID3D11SamplerState> engineSampler;
                ID3D11Buffer* rawConstants{};
                ID3D11ShaderResourceView* rawResources[4]{};
                ID3D11UnorderedAccessView* rawOutput{};
                ID3D11SamplerState* rawSampler{};
                context->CSGetConstantBuffers(0, 1, &rawConstants);
                context->CSGetShaderResources(0, 4, rawResources);
                context->CSGetUnorderedAccessViews(0, 1, &rawOutput);
                context->CSGetSamplers(0, 1, &rawSampler);
                engineConstants.Attach(rawConstants);
                engineDepth.Attach(rawResources[0]);
                engineNormals.Attach(rawResources[1]);
                for (std::size_t index = 2; index < 4; ++index) {
                    if (rawResources[index]) {
                        if (index == 3) {
                            engineMotion.Attach(rawResources[index]);
                        } else {
                            rawResources[index]->Release();
                        }
                    }
                }
                engineOutput.Attach(rawOutput);
                engineSampler.Attach(rawSampler);
                if (!engineConstants || !engineDepth || !engineNormals ||
                    !engineMotion || !engineOutput || !engineSampler) {
                    fallback("raw-AO bindings are incomplete");
                    return false;
                }

                D3D11_TEXTURE2D_DESC depthDescription{};
                D3D11_TEXTURE2D_DESC normalDescription{};
                D3D11_TEXTURE2D_DESC outputDescription{};
                ComPtr<ID3D11Texture2D> sourceDepth;
                ComPtr<ID3D11Texture2D> sourceNormals;
                ComPtr<ID3D11Texture2D> outputTexture;
                if (!textureFromView(
                        engineDepth.Get(), sourceDepth, depthDescription) ||
                    !textureFromView(
                        engineNormals.Get(), sourceNormals, normalDescription) ||
                    !textureFromView(
                        engineOutput.Get(), outputTexture, outputDescription) ||
                    !validContract(
                        depthDescription,
                        normalDescription,
                        outputDescription,
                        engineDispatchX,
                        engineDispatchY)) {
                    fallback("raw-AO texture contract is not the verified FO4VR layout");
                    return false;
                }

                ComPtr<ID3D11Device> device;
                context->GetDevice(device.ReleaseAndGetAddressOf());
                if (!device || !ensureResources(
                        device.Get(), depthDescription, normalDescription,
                        outputDescription)) {
                    fallback("private D3D11 resources or shaders could not be created");
                    return false;
                }

                render::ScopedComputeState state(
                    context,
                    render::ComputeStateFootprint{
                        .firstShaderResource = 0,
                        .shaderResourceCount = 4,
                        .firstUnorderedAccess = 0,
                        .unorderedAccessCount = 1,
                        .firstSampler = 0,
                        .samplerCount = 4,
                        .firstConstantBuffer = 0,
                        .constantBufferCount = 2,
                    });
                if (!state.captured()) {
                    fallback("compute-state transaction could not be captured");
                    return false;
                }

                context->CopyResource(depth_.texture.Get(), sourceDepth.Get());
                context->CopyResource(normals_.texture.Get(), sourceNormals.Get());
                const bool consecutiveFrame = historyValid_ &&
                    cameraGeneration_ == lastCameraGeneration_ + 1;
                PipelineConstants constants = makeConstants(
                    depthDescription.Width,
                    depthDescription.Height,
                    outputDescription.Width,
                    outputDescription.Height,
                    consecutiveFrame);
                context->UpdateSubresource(
                    constantsBuffer_.Get(), 0, nullptr, &constants, 0, 0);
                ID3D11Buffer* constantBuffers[]{
                    engineConstants.Get(), constantsBuffer_.Get()
                };
                context->CSSetConstantBuffers(0, 2, constantBuffers);
                auto* sampler = engineSampler.Get();
                context->CSSetSamplers(0, 1, &sampler);

                runPass(
                    context,
                    evaluateShader_.Get(),
                    { depth_.srv.Get(), normals_.srv.Get(), nullptr },
                    rawAo_.uav.Get(),
                    depthDescription.Width,
                    depthDescription.Height);
                runPass(
                    context,
                    temporalShader_.Get(),
                    { rawAo_.srv.Get(), history_[historyReadIndex_].srv.Get(),
                        engineMotion.Get() },
                    history_[1u - historyReadIndex_].uav.Get(),
                    depthDescription.Width,
                    depthDescription.Height);
                runPass(
                    context,
                    denoiseHShader_.Get(),
                    { history_[1u - historyReadIndex_].srv.Get(), nullptr,
                        nullptr },
                    denoiseA_.uav.Get(),
                    depthDescription.Width,
                    depthDescription.Height);
                runPass(
                    context,
                    denoiseVShader_.Get(),
                    { denoiseA_.srv.Get(), nullptr, nullptr },
                    denoiseB_.uav.Get(),
                    depthDescription.Width,
                    depthDescription.Height);
                runPass(
                    context,
                    downsampleShader_.Get(),
                    { denoiseB_.srv.Get(), nullptr, nullptr },
                    halfAo_.uav.Get(),
                    outputDescription.Width,
                    outputDescription.Height);
                runPass(
                    context,
                    stereoSyncShader_.Get(),
                    { halfAo_.srv.Get(), nullptr, nullptr },
                    synchronizedAo_.uav.Get(),
                    outputDescription.Width,
                    outputDescription.Height);
                runPass(
                    context,
                    packShader_.Get(),
                    { synchronizedAo_.srv.Get(), nullptr, nullptr },
                    engineOutput.Get(),
                    outputDescription.Width,
                    outputDescription.Height);

                historyReadIndex_ = 1u - historyReadIndex_;
                historyValid_ = true;
                lastCameraGeneration_ = cameraGeneration_;
                executions_.fetch_add(1, std::memory_order_relaxed);
                if (!firstExecutionLogged_.exchange(
                        true, std::memory_order_acq_rel)) {
                    logging::info(
                        "Standalone stereo GTAO executed: full={}x{}, engineAO={}x{}, temporalHistory={}, passes=7; corrected SAO remains the fail-closed fallback.",
                        depthDescription.Width,
                        depthDescription.Height,
                        outputDescription.Width,
                        outputDescription.Height,
                        consecutiveFrame);
                }
                return true;
            }

            [[nodiscard]] GtaoPipelineSnapshot snapshot() const noexcept
            {
                return {
                    .cameraQualified = cameraQualified_.load(
                        std::memory_order_acquire),
                    .resourcesReady = resourcesReady_.load(
                        std::memory_order_acquire),
                    .cameraFrames = cameraFrames_.load(
                        std::memory_order_relaxed),
                    .executions = executions_.load(std::memory_order_relaxed),
                    .fallbacks = fallbacks_.load(std::memory_order_relaxed),
                    .resourceRebuilds = resourceRebuilds_.load(
                        std::memory_order_relaxed),
                };
            }

        private:
            [[nodiscard]] static bool validContract(
                const D3D11_TEXTURE2D_DESC& depth,
                const D3D11_TEXTURE2D_DESC& normals,
                const D3D11_TEXTURE2D_DESC& output,
                UINT dispatchX,
                UINT dispatchY) noexcept
            {
                return depth.Width == output.Width * 2u &&
                    depth.Height == output.Height * 2u &&
                    normals.Width == depth.Width &&
                    normals.Height == depth.Height &&
                    depth.ArraySize == 1 && normals.ArraySize == 1 &&
                    output.ArraySize == 1 && depth.SampleDesc.Count == 1 &&
                    normals.SampleDesc.Count == 1 &&
                    output.SampleDesc.Count == 1 &&
                    depth.Format == DXGI_FORMAT_R32_FLOAT &&
                    normals.Format == DXGI_FORMAT_R16G16_UNORM &&
                    output.Format == DXGI_FORMAT_R8G8B8A8_UNORM &&
                    dispatchX * 16u >= output.Width &&
                    dispatchY * 16u >= output.Height;
            }

            [[nodiscard]] bool ensureResources(
                ID3D11Device* device,
                const D3D11_TEXTURE2D_DESC& depthDescription,
                const D3D11_TEXTURE2D_DESC& normalDescription,
                const D3D11_TEXTURE2D_DESC& outputDescription) noexcept
            {
                if (device_.Get() == device && resourcesReady_.load(
                        std::memory_order_acquire) &&
                    fullWidth_ == depthDescription.Width &&
                    fullHeight_ == depthDescription.Height &&
                    halfWidth_ == outputDescription.Width &&
                    halfHeight_ == outputDescription.Height) {
                    return true;
                }
                releaseResources();
                device_ = device;
                fullWidth_ = depthDescription.Width;
                fullHeight_ = depthDescription.Height;
                halfWidth_ = outputDescription.Width;
                halfHeight_ = outputDescription.Height;

                D3D11_TEXTURE2D_DESC depthCopy = depthDescription;
                depthCopy.Usage = D3D11_USAGE_DEFAULT;
                depthCopy.BindFlags = D3D11_BIND_SHADER_RESOURCE;
                depthCopy.CPUAccessFlags = 0;
                depthCopy.MiscFlags = 0;
                D3D11_TEXTURE2D_DESC normalCopy = normalDescription;
                normalCopy.Usage = D3D11_USAGE_DEFAULT;
                normalCopy.BindFlags = D3D11_BIND_SHADER_RESOURCE;
                normalCopy.CPUAccessFlags = 0;
                normalCopy.MiscFlags = 0;
                if (!createSampledCopy(device, depthCopy, depth_) ||
                    !createSampledCopy(device, normalCopy, normals_) ||
                    !createWorkingTexture(
                        device, fullWidth_, fullHeight_, rawAo_) ||
                    !createWorkingTexture(
                        device, fullWidth_, fullHeight_, history_[0]) ||
                    !createWorkingTexture(
                        device, fullWidth_, fullHeight_, history_[1]) ||
                    !createWorkingTexture(
                        device, fullWidth_, fullHeight_, denoiseA_) ||
                    !createWorkingTexture(
                        device, fullWidth_, fullHeight_, denoiseB_) ||
                    !createWorkingTexture(
                        device, halfWidth_, halfHeight_, halfAo_) ||
                    !createWorkingTexture(
                        device, halfWidth_, halfHeight_, synchronizedAo_) ||
                    !createConstantBuffer(device) ||
                    !createShaders(device)) {
                    releaseResources();
                    return false;
                }
                historyReadIndex_ = 0;
                historyValid_ = false;
                lastCameraGeneration_ = 0;
                resourcesReady_.store(true, std::memory_order_release);
                resourceRebuilds_.fetch_add(1, std::memory_order_relaxed);
                return true;
            }

            [[nodiscard]] static bool createSampledCopy(
                ID3D11Device* device,
                const D3D11_TEXTURE2D_DESC& description,
                TextureViews& target) noexcept
            {
                return SUCCEEDED(device->CreateTexture2D(
                           &description,
                           nullptr,
                           target.texture.ReleaseAndGetAddressOf())) &&
                    target.texture &&
                    SUCCEEDED(device->CreateShaderResourceView(
                        target.texture.Get(),
                        nullptr,
                        target.srv.ReleaseAndGetAddressOf())) && target.srv;
            }

            [[nodiscard]] static bool createWorkingTexture(
                ID3D11Device* device,
                UINT width,
                UINT height,
                TextureViews& target) noexcept
            {
                D3D11_TEXTURE2D_DESC description{};
                description.Width = width;
                description.Height = height;
                description.MipLevels = 1;
                description.ArraySize = 1;
                description.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
                description.SampleDesc.Count = 1;
                description.Usage = D3D11_USAGE_DEFAULT;
                description.BindFlags = D3D11_BIND_SHADER_RESOURCE |
                    D3D11_BIND_UNORDERED_ACCESS;
                return SUCCEEDED(device->CreateTexture2D(
                           &description,
                           nullptr,
                           target.texture.ReleaseAndGetAddressOf())) &&
                    target.texture &&
                    SUCCEEDED(device->CreateShaderResourceView(
                        target.texture.Get(),
                        nullptr,
                        target.srv.ReleaseAndGetAddressOf())) && target.srv &&
                    SUCCEEDED(device->CreateUnorderedAccessView(
                        target.texture.Get(),
                        nullptr,
                        target.uav.ReleaseAndGetAddressOf())) && target.uav;
            }

            [[nodiscard]] bool createConstantBuffer(ID3D11Device* device)
                noexcept
            {
                D3D11_BUFFER_DESC description{};
                description.ByteWidth = sizeof(PipelineConstants);
                description.Usage = D3D11_USAGE_DEFAULT;
                description.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
                return SUCCEEDED(device->CreateBuffer(
                           &description,
                           nullptr,
                           constantsBuffer_.ReleaseAndGetAddressOf())) &&
                    constantsBuffer_;
            }

            [[nodiscard]] bool createShaders(ID3D11Device* device) noexcept
            {
                const auto create = [device](
                                        const void* data,
                                        std::size_t size,
                                        ComPtr<ID3D11ComputeShader>& shader) {
                    return SUCCEEDED(device->CreateComputeShader(
                               data,
                               size,
                               nullptr,
                               shader.ReleaseAndGetAddressOf())) && shader;
                };
                return create(
                           gpfix_gtao_evaluate_cs,
                           sizeof(gpfix_gtao_evaluate_cs),
                           evaluateShader_) &&
                    create(
                        gpfix_gtao_temporal_cs,
                        sizeof(gpfix_gtao_temporal_cs),
                        temporalShader_) &&
                    create(
                        gpfix_gtao_denoise_h_cs,
                        sizeof(gpfix_gtao_denoise_h_cs),
                        denoiseHShader_) &&
                    create(
                        gpfix_gtao_denoise_v_cs,
                        sizeof(gpfix_gtao_denoise_v_cs),
                        denoiseVShader_) &&
                    create(
                        gpfix_gtao_downsample_cs,
                        sizeof(gpfix_gtao_downsample_cs),
                        downsampleShader_) &&
                    create(
                        gpfix_gtao_stereo_sync_cs,
                        sizeof(gpfix_gtao_stereo_sync_cs),
                        stereoSyncShader_) &&
                    create(
                        gpfix_gtao_pack_cs,
                        sizeof(gpfix_gtao_pack_cs),
                        packShader_);
            }

            [[nodiscard]] PipelineConstants makeConstants(
                UINT fullWidth,
                UINT fullHeight,
                UINT halfWidth,
                UINT halfHeight,
                bool historyValid) const noexcept
            {
                PipelineConstants constants{};
                constants.fullExtent = {
                    static_cast<float>(fullWidth),
                    static_cast<float>(fullHeight),
                    1.0F / static_cast<float>(fullWidth),
                    1.0F / static_cast<float>(fullHeight),
                };
                constants.halfExtent = {
                    static_cast<float>(halfWidth),
                    static_cast<float>(halfHeight),
                    1.0F / static_cast<float>(halfWidth),
                    1.0F / static_cast<float>(halfHeight),
                };
                constants.currentViewProjection =
                    cameraFrame_.viewProjectionUnjittered;
                constants.previousViewProjection =
                    cameraFrame_.previousViewProjectionUnjittered;
                constants.inverseView = cameraFrame_.inverseView;
                constants.currentPositionAdjust = {
                    cameraFrame_.positionAdjustLeft,
                    cameraFrame_.positionAdjustRight,
                };
                constants.previousPositionAdjust = {
                    cameraFrame_.previousPositionAdjustLeft,
                    cameraFrame_.previousPositionAdjustRight,
                };
                constants.pipelineInfo = {
                    historyValid ? 1.0F : 0.0F,
                    cameraValid_ ? 1.0F : 0.0F,
                    static_cast<float>(cameraGeneration_ & 63u),
                    0.0F,
                };
                return constants;
            }

            static void runPass(
                ID3D11DeviceContext* context,
                ID3D11ComputeShader* shader,
                const std::array<ID3D11ShaderResourceView*, 3>& resources,
                ID3D11UnorderedAccessView* output,
                UINT width,
                UINT height) noexcept
            {
                context->CSSetShader(shader, nullptr, 0);
                context->CSSetShaderResources(
                    0,
                    static_cast<UINT>(resources.size()),
                    resources.data());
                context->CSSetUnorderedAccessViews(0, 1, &output, nullptr);
                context->Dispatch((width + 7u) / 8u, (height + 7u) / 8u, 1);
                std::array<ID3D11ShaderResourceView*, 3> nullResources{};
                ID3D11UnorderedAccessView* nullOutput{};
                context->CSSetUnorderedAccessViews(
                    0, 1, &nullOutput, nullptr);
                context->CSSetShaderResources(
                    0,
                    static_cast<UINT>(nullResources.size()),
                    nullResources.data());
            }

            void releaseResources() noexcept
            {
                resourcesReady_.store(false, std::memory_order_release);
                evaluateShader_.Reset();
                temporalShader_.Reset();
                denoiseHShader_.Reset();
                denoiseVShader_.Reset();
                downsampleShader_.Reset();
                stereoSyncShader_.Reset();
                packShader_.Reset();
                constantsBuffer_.Reset();
                depth_.reset();
                normals_.reset();
                rawAo_.reset();
                history_[0].reset();
                history_[1].reset();
                denoiseA_.reset();
                denoiseB_.reset();
                halfAo_.reset();
                synchronizedAo_.reset();
                device_.Reset();
                fullWidth_ = 0;
                fullHeight_ = 0;
                halfWidth_ = 0;
                halfHeight_ = 0;
                historyValid_ = false;
            }

            void fallback(const char* reason) noexcept
            {
                historyValid_ = false;
                fallbacks_.fetch_add(1, std::memory_order_relaxed);
                if (!firstFallbackLogged_.exchange(
                        true, std::memory_order_acq_rel)) {
                    logging::warn(
                        "Standalone GTAO fell back to corrected SAO: {}.",
                        reason ? reason : "unknown failure");
                }
            }

            ComPtr<ID3D11Buffer> cameraBuffer_;
            std::atomic<ID3D11Buffer*> cameraBufferIdentity_{};
            Fo4VrFrameBuffer cameraFrame_{};
            bool cameraValid_{};
            std::uint64_t cameraGeneration_{};
            std::uint64_t lastCameraGeneration_{};

            ComPtr<ID3D11Device> device_;
            UINT fullWidth_{};
            UINT fullHeight_{};
            UINT halfWidth_{};
            UINT halfHeight_{};
            TextureViews depth_;
            TextureViews normals_;
            TextureViews rawAo_;
            std::array<TextureViews, 2> history_;
            TextureViews denoiseA_;
            TextureViews denoiseB_;
            TextureViews halfAo_;
            TextureViews synchronizedAo_;
            ComPtr<ID3D11Buffer> constantsBuffer_;
            ComPtr<ID3D11ComputeShader> evaluateShader_;
            ComPtr<ID3D11ComputeShader> temporalShader_;
            ComPtr<ID3D11ComputeShader> denoiseHShader_;
            ComPtr<ID3D11ComputeShader> denoiseVShader_;
            ComPtr<ID3D11ComputeShader> downsampleShader_;
            ComPtr<ID3D11ComputeShader> stereoSyncShader_;
            ComPtr<ID3D11ComputeShader> packShader_;
            std::size_t historyReadIndex_{};
            bool historyValid_{};

            std::atomic_bool cameraQualified_{};
            std::atomic_bool resourcesReady_{};
            std::atomic_bool firstExecutionLogged_{};
            std::atomic_bool firstFallbackLogged_{};
            std::atomic_uint64_t cameraFrames_{};
            std::atomic_uint64_t executions_{};
            std::atomic_uint64_t fallbacks_{};
            std::atomic_uint64_t resourceRebuilds_{};
        };

        [[nodiscard]] StandaloneGtao& pipeline() noexcept
        {
            static StandaloneGtao instance;
            return instance;
        }
    }

    void observeGtaoCameraBinding(ID3D11DeviceContext* context) noexcept
    {
        pipeline().observeCameraBinding(context);
    }

    void observeGtaoMap(
        ID3D11Resource* resource,
        UINT subresource,
        D3D11_MAP mapType,
        const D3D11_MAPPED_SUBRESOURCE& mapped) noexcept
    {
        pipeline().observeMap(resource, subresource, mapType, mapped);
    }

    void observeGtaoUnmap(
        ID3D11Resource* resource,
        UINT subresource) noexcept
    {
        pipeline().observeUnmap(resource, subresource);
    }

    bool executeStandaloneGtao(
        ID3D11DeviceContext* context,
        UINT engineDispatchX,
        UINT engineDispatchY,
        UINT engineDispatchZ) noexcept
    {
        return pipeline().execute(
            context,
            engineDispatchX,
            engineDispatchY,
            engineDispatchZ);
    }

    GtaoPipelineSnapshot gtaoPipelineSnapshot() noexcept
    {
        return pipeline().snapshot();
    }
}

#include "PCH.h"

#include "diagnostics/DirectionalShadowCapture.h"

#include <d3d11.h>
#include <dxgi.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <initializer_list>

namespace gpfix::diagnostics
{
    namespace
    {
        constexpr UINT kDFLightConstantBufferSlot = 2;
        constexpr UINT kStereoConstantBufferSlot = 8;
        constexpr UINT kCameraConstantBufferSlot = 12;
        constexpr UINT kSceneDepthResourceSlot = 3;
        constexpr UINT kShadowMapResourceSlot = 5;
        constexpr UINT kDFLightRequiredBytes =
            kDirectionalShadowDFLightRegisterCount *
            sizeof(DirectionalShadowRegister);
        constexpr UINT kStereoRequiredBytes =
            kDirectionalShadowStereoRegisterCount *
            sizeof(DirectionalShadowRegister);
        constexpr UINT kCameraRequiredBytes =
            51 * sizeof(DirectionalShadowRegister);
        constexpr std::uint8_t kAllBuffersReady = 0b111;
        constexpr auto kInitialCaptureDelay = std::chrono::seconds(3);
        constexpr auto kCaptureInterval = std::chrono::milliseconds(500);

        enum class CapturePhase : std::uint8_t
        {
            idle,
            cooldown,
            copyIssued,
            complete,
            failed,
        };

        struct StagingBuffers
        {
            Microsoft::WRL::ComPtr<ID3D11Buffer> dflight;
            Microsoft::WRL::ComPtr<ID3D11Buffer> stereo;
            Microsoft::WRL::ComPtr<ID3D11Buffer> camera;
        };

        struct PendingCapture
        {
            Microsoft::WRL::ComPtr<ID3D11DeviceContext> context;
            std::uint8_t readyMask{};
            UINT dflightBytes{};
            UINT stereoBytes{};
            UINT cameraBytes{};
            std::uint64_t elapsedMilliseconds{};
            std::size_t viewportCount{};
            std::array<DirectionalShadowViewport,
                kDirectionalShadowViewportCount>
                viewports{};
            DirectionalShadowResourceBinding sceneDepth{};
            DirectionalShadowResourceBinding shadowMap{};
            std::array<DirectionalShadowRegister,
                kDirectionalShadowDFLightRegisterCount>
                dflight{};
            std::array<DirectionalShadowRegister,
                kDirectionalShadowStereoRegisterCount>
                stereo{};
            std::array<DirectionalShadowRegister,
                kDirectionalShadowCameraRegisterCount>
                camera{};
        };

        using CaptureClock = std::chrono::steady_clock;

        StagingBuffers stagingBuffers;
        PendingCapture pendingCapture;
        std::atomic<CapturePhase> capturePhase{ CapturePhase::idle };
        std::atomic_flag captureWriter = ATOMIC_FLAG_INIT;
        std::atomic_bool captureArmed{};
        std::atomic_bool copyIssued{};
        std::atomic_bool captureValid{ true };
        std::atomic_uint64_t targetExecutions{};
        std::atomic_uint64_t pendingMaps{};
        std::atomic_uint32_t captureResult{};
        std::atomic_size_t capturedFrameCount{};
        std::array<DirectionalShadowCaptureFrame,
            kDirectionalShadowCaptureFrameCount>
            capturedFrames{};
        CaptureClock::time_point captureEpoch{};
        CaptureClock::time_point nextCaptureTime{};

        [[nodiscard]] std::size_t registerCount(
            const UINT byteWidth,
            const std::size_t capacity) noexcept
        {
            return (std::min)(
                static_cast<std::size_t>(byteWidth) /
                    sizeof(DirectionalShadowRegister),
                capacity);
        }

        [[nodiscard]] bool validConstantBuffer(
            ID3D11Buffer* buffer,
            const UINT requiredBytes,
            D3D11_BUFFER_DESC& description) noexcept
        {
            if (!buffer) {
                return false;
            }
            buffer->GetDesc(&description);
            return description.ByteWidth >= requiredBytes &&
                (description.BindFlags & D3D11_BIND_CONSTANT_BUFFER) != 0;
        }

        [[nodiscard]] HRESULT ensureStagingBuffer(
            ID3D11Device* device,
            const UINT byteWidth,
            Microsoft::WRL::ComPtr<ID3D11Buffer>& output) noexcept
        {
            if (!device || byteWidth == 0) {
                return E_INVALIDARG;
            }
            if (output) {
                D3D11_BUFFER_DESC existing{};
                output->GetDesc(&existing);
                if (existing.ByteWidth == byteWidth &&
                    existing.Usage == D3D11_USAGE_STAGING &&
                    existing.CPUAccessFlags == D3D11_CPU_ACCESS_READ) {
                    return S_OK;
                }
                output.Reset();
            }
            D3D11_BUFFER_DESC description{};
            description.ByteWidth = byteWidth;
            description.Usage = D3D11_USAGE_STAGING;
            description.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            ID3D11Buffer* created{};
            const auto result = device->CreateBuffer(
                &description,
                nullptr,
                &created);
            output.Attach(created);
            return SUCCEEDED(result) && !output ? E_POINTER : result;
        }

        [[nodiscard]] DirectionalShadowResourceBinding describeResource(
            ID3D11ShaderResourceView* view) noexcept
        {
            DirectionalShadowResourceBinding output;
            if (!view) {
                return output;
            }
            D3D11_SHADER_RESOURCE_VIEW_DESC viewDescription{};
            view->GetDesc(&viewDescription);
            output.present = true;
            output.viewFormat = static_cast<std::uint32_t>(
                viewDescription.Format);
            output.viewDimension = static_cast<std::uint32_t>(
                viewDescription.ViewDimension);
            if (viewDescription.ViewDimension ==
                D3D11_SRV_DIMENSION_TEXTURE2D) {
                output.mostDetailedMip =
                    viewDescription.Texture2D.MostDetailedMip;
                output.mipLevels = viewDescription.Texture2D.MipLevels;
                output.viewArraySize = 1;
            } else if (viewDescription.ViewDimension ==
                       D3D11_SRV_DIMENSION_TEXTURE2DARRAY) {
                output.mostDetailedMip =
                    viewDescription.Texture2DArray.MostDetailedMip;
                output.mipLevels =
                    viewDescription.Texture2DArray.MipLevels;
                output.firstArraySlice =
                    viewDescription.Texture2DArray.FirstArraySlice;
                output.viewArraySize =
                    viewDescription.Texture2DArray.ArraySize;
            }
            Microsoft::WRL::ComPtr<ID3D11Resource> resource;
            view->GetResource(&resource);
            Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
            if (!resource || FAILED(resource.As(&texture))) {
                return output;
            }
            D3D11_TEXTURE2D_DESC description{};
            texture->GetDesc(&description);
            output.resourceFormat = static_cast<std::uint32_t>(
                description.Format);
            output.width = description.Width;
            output.height = description.Height;
            output.resourceArraySize = description.ArraySize;
            return output;
        }

        template <std::size_t RegisterCount>
        [[nodiscard]] HRESULT mapStagingBuffer(
            ID3D11DeviceContext* context,
            ID3D11Buffer* staging,
            const UINT sourceBytes,
            std::array<DirectionalShadowRegister, RegisterCount>& output)
            noexcept
        {
            if (!context || !staging || sourceBytes == 0) {
                return E_INVALIDARG;
            }
            D3D11_MAPPED_SUBRESOURCE mapped{};
            const auto result = context->Map(
                staging,
                0,
                D3D11_MAP_READ,
                D3D11_MAP_FLAG_DO_NOT_WAIT,
                &mapped);
            if (FAILED(result)) {
                return result;
            }
            if (!mapped.pData) {
                context->Unmap(staging, 0);
                return E_POINTER;
            }
            output = {};
            std::memcpy(
                output.data(),
                mapped.pData,
                (std::min)(sizeof(output), static_cast<std::size_t>(sourceBytes)));
            context->Unmap(staging, 0);
            return S_OK;
        }

        template <std::size_t RegisterCount>
        [[nodiscard]] bool finiteRegisters(
            const std::array<DirectionalShadowRegister, RegisterCount>& values,
            const std::initializer_list<std::size_t> indices) noexcept
        {
            for (const auto index : indices) {
                if (index >= values.size()) {
                    return false;
                }
                for (const auto value : values[index]) {
                    if (!std::isfinite(value)) {
                        return false;
                    }
                }
            }
            return true;
        }

        [[nodiscard]] bool validFrame(
            const DirectionalShadowCaptureFrame& frame) noexcept
        {
            if (frame.dflightRegisterCount <
                    kDirectionalShadowDFLightRegisterCount ||
                frame.stereoRegisterCount <
                    kDirectionalShadowStereoRegisterCount ||
                frame.cameraRegisterCount < 51 ||
                frame.viewportCount == 0 ||
                !frame.sceneDepth.present || !frame.shadowMap.present ||
                frame.shadowMap.viewDimension !=
                    D3D11_SRV_DIMENSION_TEXTURE2DARRAY ||
                frame.shadowMap.viewArraySize == 0) {
                return false;
            }
            if (!finiteRegisters(
                    frame.dflight,
                    { 0, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20,
                        21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31,
                        32, 33, 34, 35, 36, 37, 38, 39, 42, 45 }) ||
                !finiteRegisters(frame.stereo, { 0 }) ||
                !finiteRegisters(
                    frame.camera,
                    { 0, 1, 2, 32, 33, 34, 35, 36, 37, 38, 39,
                        40, 41, 42, 43, 44, 45, 46, 47 })) {
                return false;
            }
            float matrixMagnitude{};
            for (std::size_t row = 13; row <= 36; ++row) {
                for (const auto value : frame.dflight[row]) {
                    matrixMagnitude += std::abs(value);
                }
            }
            return matrixMagnitude > 0.0f;
        }

        void failCapture(const HRESULT result) noexcept
        {
            captureResult.store(
                static_cast<std::uint32_t>(result),
                std::memory_order_relaxed);
            capturePhase.store(CapturePhase::failed, std::memory_order_release);
        }

        void issueCapture(
            ID3D11DeviceContext* context,
            const CaptureClock::time_point now) noexcept
        {
            if (!context ||
                context->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE) {
                return;
            }

            ID3D11Buffer* acquiredDFLight{};
            ID3D11Buffer* acquiredStereo{};
            ID3D11Buffer* acquiredCamera{};
            context->PSGetConstantBuffers(
                kDFLightConstantBufferSlot,
                1,
                &acquiredDFLight);
            context->PSGetConstantBuffers(
                kStereoConstantBufferSlot,
                1,
                &acquiredStereo);
            context->PSGetConstantBuffers(
                kCameraConstantBufferSlot,
                1,
                &acquiredCamera);
            Microsoft::WRL::ComPtr<ID3D11Buffer> nativeDFLight;
            Microsoft::WRL::ComPtr<ID3D11Buffer> nativeStereo;
            Microsoft::WRL::ComPtr<ID3D11Buffer> nativeCamera;
            nativeDFLight.Attach(acquiredDFLight);
            nativeStereo.Attach(acquiredStereo);
            nativeCamera.Attach(acquiredCamera);

            ID3D11ShaderResourceView* acquiredSceneDepth{};
            ID3D11ShaderResourceView* acquiredShadowMap{};
            context->PSGetShaderResources(
                kSceneDepthResourceSlot,
                1,
                &acquiredSceneDepth);
            context->PSGetShaderResources(
                kShadowMapResourceSlot,
                1,
                &acquiredShadowMap);
            Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> sceneDepth;
            Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> shadowMap;
            sceneDepth.Attach(acquiredSceneDepth);
            shadowMap.Attach(acquiredShadowMap);

            D3D11_BUFFER_DESC dflightDescription{};
            D3D11_BUFFER_DESC stereoDescription{};
            D3D11_BUFFER_DESC cameraDescription{};
            if (!validConstantBuffer(
                    nativeDFLight.Get(),
                    kDFLightRequiredBytes,
                    dflightDescription) ||
                !validConstantBuffer(
                    nativeStereo.Get(),
                    kStereoRequiredBytes,
                    stereoDescription) ||
                !validConstantBuffer(
                    nativeCamera.Get(),
                    kCameraRequiredBytes,
                    cameraDescription)) {
                failCapture(E_INVALIDARG);
                return;
            }

            ID3D11Device* acquiredDevice{};
            context->GetDevice(&acquiredDevice);
            Microsoft::WRL::ComPtr<ID3D11Device> device;
            device.Attach(acquiredDevice);
            if (!device) {
                failCapture(E_POINTER);
                return;
            }
            auto result = ensureStagingBuffer(
                device.Get(),
                dflightDescription.ByteWidth,
                stagingBuffers.dflight);
            if (FAILED(result)) {
                failCapture(result);
                return;
            }
            result = ensureStagingBuffer(
                device.Get(),
                stereoDescription.ByteWidth,
                stagingBuffers.stereo);
            if (FAILED(result)) {
                failCapture(result);
                return;
            }
            result = ensureStagingBuffer(
                device.Get(),
                cameraDescription.ByteWidth,
                stagingBuffers.camera);
            if (FAILED(result)) {
                failCapture(result);
                return;
            }

            pendingCapture = {};
            pendingCapture.context = context;
            pendingCapture.dflightBytes = dflightDescription.ByteWidth;
            pendingCapture.stereoBytes = stereoDescription.ByteWidth;
            pendingCapture.cameraBytes = cameraDescription.ByteWidth;
            pendingCapture.elapsedMilliseconds =
                static_cast<std::uint64_t>(
                    std::chrono::duration_cast<std::chrono::milliseconds>(
                        now - captureEpoch)
                        .count());
            pendingCapture.sceneDepth = describeResource(sceneDepth.Get());
            pendingCapture.shadowMap = describeResource(shadowMap.Get());

            std::array<D3D11_VIEWPORT,
                kDirectionalShadowViewportCount>
                nativeViewports{};
            UINT viewportCount = static_cast<UINT>(nativeViewports.size());
            context->RSGetViewports(&viewportCount, nativeViewports.data());
            pendingCapture.viewportCount = (std::min)(
                static_cast<std::size_t>(viewportCount),
                nativeViewports.size());
            for (std::size_t index = 0;
                 index < pendingCapture.viewportCount;
                 ++index) {
                const auto& source = nativeViewports[index];
                pendingCapture.viewports[index] = {
                    source.TopLeftX,
                    source.TopLeftY,
                    source.Width,
                    source.Height,
                    source.MinDepth,
                    source.MaxDepth,
                };
            }

            context->CopyResource(
                stagingBuffers.dflight.Get(), nativeDFLight.Get());
            context->CopyResource(
                stagingBuffers.stereo.Get(), nativeStereo.Get());
            context->CopyResource(
                stagingBuffers.camera.Get(), nativeCamera.Get());
            copyIssued.store(true, std::memory_order_relaxed);
            captureResult.store(
                static_cast<std::uint32_t>(DXGI_ERROR_WAS_STILL_DRAWING),
                std::memory_order_relaxed);
            capturePhase.store(
                CapturePhase::copyIssued,
                std::memory_order_release);
        }

        template <std::size_t RegisterCount>
        [[nodiscard]] bool pollBuffer(
            ID3D11DeviceContext* context,
            ID3D11Buffer* staging,
            const UINT sourceBytes,
            std::array<DirectionalShadowRegister, RegisterCount>& output,
            const std::uint8_t readyBit) noexcept
        {
            if ((pendingCapture.readyMask & readyBit) != 0) {
                return true;
            }
            const auto result = mapStagingBuffer(
                context,
                staging,
                sourceBytes,
                output);
            captureResult.store(
                static_cast<std::uint32_t>(result),
                std::memory_order_relaxed);
            if (result == DXGI_ERROR_WAS_STILL_DRAWING) {
                pendingMaps.fetch_add(1, std::memory_order_relaxed);
                return false;
            }
            if (FAILED(result)) {
                failCapture(result);
                return false;
            }
            pendingCapture.readyMask |= readyBit;
            return true;
        }

        void pollCapture(
            ID3D11DeviceContext* context,
            const CaptureClock::time_point now) noexcept
        {
            if (pendingCapture.context.Get() != context) {
                return;
            }
            (void)pollBuffer(
                context,
                stagingBuffers.dflight.Get(),
                pendingCapture.dflightBytes,
                pendingCapture.dflight,
                0b001);
            if (capturePhase.load(std::memory_order_relaxed) ==
                CapturePhase::failed) {
                return;
            }
            (void)pollBuffer(
                context,
                stagingBuffers.stereo.Get(),
                pendingCapture.stereoBytes,
                pendingCapture.stereo,
                0b010);
            if (capturePhase.load(std::memory_order_relaxed) ==
                CapturePhase::failed) {
                return;
            }
            (void)pollBuffer(
                context,
                stagingBuffers.camera.Get(),
                pendingCapture.cameraBytes,
                pendingCapture.camera,
                0b100);
            if (capturePhase.load(std::memory_order_relaxed) ==
                    CapturePhase::failed ||
                pendingCapture.readyMask != kAllBuffersReady) {
                return;
            }

            const auto frameIndex =
                capturedFrameCount.load(std::memory_order_relaxed);
            if (frameIndex >= capturedFrames.size()) {
                failCapture(E_BOUNDS);
                return;
            }
            auto& frame = capturedFrames[frameIndex];
            frame.elapsedMilliseconds = pendingCapture.elapsedMilliseconds;
            frame.dflightRegisterCount = registerCount(
                pendingCapture.dflightBytes,
                frame.dflight.size());
            frame.stereoRegisterCount = registerCount(
                pendingCapture.stereoBytes,
                frame.stereo.size());
            frame.cameraRegisterCount = registerCount(
                pendingCapture.cameraBytes,
                frame.camera.size());
            frame.viewportCount = pendingCapture.viewportCount;
            frame.viewports = pendingCapture.viewports;
            frame.sceneDepth = pendingCapture.sceneDepth;
            frame.shadowMap = pendingCapture.shadowMap;
            frame.dflight = pendingCapture.dflight;
            frame.stereo = pendingCapture.stereo;
            frame.camera = pendingCapture.camera;
            frame.valid = validFrame(frame);
            captureValid.store(
                captureValid.load(std::memory_order_relaxed) && frame.valid,
                std::memory_order_relaxed);

            const auto frameCount = frameIndex + 1;
            capturedFrameCount.store(frameCount, std::memory_order_relaxed);
            captureResult.store(
                static_cast<std::uint32_t>(S_OK),
                std::memory_order_relaxed);
            pendingCapture = {};
            if (frameCount == capturedFrames.size()) {
                capturePhase.store(
                    CapturePhase::complete,
                    std::memory_order_release);
            } else {
                nextCaptureTime = now + kCaptureInterval;
                capturePhase.store(
                    CapturePhase::cooldown,
                    std::memory_order_release);
            }
        }
    }

    bool directionalShadowCaptureNeedsDraw() noexcept
    {
        const auto phase = capturePhase.load(std::memory_order_acquire);
        return phase != CapturePhase::complete &&
            phase != CapturePhase::failed;
    }

    void advanceDirectionalShadowCapture(
        ID3D11DeviceContext* context) noexcept
    {
        if (!context) {
            return;
        }
        auto phase = capturePhase.load(std::memory_order_acquire);
        if (phase == CapturePhase::complete ||
            phase == CapturePhase::failed) {
            return;
        }
        if (captureWriter.test_and_set(std::memory_order_acquire)) {
            return;
        }
        targetExecutions.fetch_add(1, std::memory_order_relaxed);
        const auto now = CaptureClock::now();
        phase = capturePhase.load(std::memory_order_relaxed);
        if (phase == CapturePhase::idle) {
            captureEpoch = now;
            nextCaptureTime = now + kInitialCaptureDelay;
            captureArmed.store(true, std::memory_order_relaxed);
            capturePhase.store(
                CapturePhase::cooldown,
                std::memory_order_release);
        } else if (phase == CapturePhase::cooldown) {
            if (now >= nextCaptureTime) {
                issueCapture(context, now);
            }
        } else if (phase == CapturePhase::copyIssued) {
            pollCapture(context, now);
        }
        captureWriter.clear(std::memory_order_release);
    }

    DirectionalShadowCaptureSnapshot
        directionalShadowCaptureSnapshot() noexcept
    {
        DirectionalShadowCaptureSnapshot output;
        const auto phase = capturePhase.load(std::memory_order_acquire);
        output.armed = captureArmed.load(std::memory_order_relaxed);
        output.copyIssued = copyIssued.load(std::memory_order_relaxed);
        output.complete = phase == CapturePhase::complete;
        output.failed = phase == CapturePhase::failed;
        output.valid = captureValid.load(std::memory_order_relaxed);
        output.targetExecutions =
            targetExecutions.load(std::memory_order_relaxed);
        output.pendingMaps = pendingMaps.load(std::memory_order_relaxed);
        output.result = captureResult.load(std::memory_order_relaxed);
        output.frameCount =
            capturedFrameCount.load(std::memory_order_relaxed);
        if (output.complete || output.failed) {
            output.frames = capturedFrames;
        }
        return output;
    }
}

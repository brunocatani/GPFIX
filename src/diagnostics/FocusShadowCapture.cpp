#include "PCH.h"

#include "diagnostics/FocusShadowCapture.h"

#include <d3d11.h>
#include <dxgi.h>
#include <wrl/client.h>

#include <array>
#include <atomic>
#include <bit>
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
        constexpr std::size_t kRegisterComponentCount = 4;
        constexpr UINT kDFLightConstantBufferBytes =
            kFocusShadowDFLightRegisterCount * sizeof(FocusShadowRegister);
        constexpr UINT kStereoConstantBufferBytes =
            kFocusShadowStereoRegisterCount * sizeof(FocusShadowRegister);
        constexpr UINT kCameraConstantBufferBytes =
            kFocusShadowCameraRegisterCount * sizeof(FocusShadowRegister);
        constexpr std::uint8_t kAllBuffersReady = 0b111;

        enum class CapturePhase : std::uint8_t
        {
            idle,
            copyIssued,
            complete,
            failed,
        };

        struct CaptureResources
        {
            Microsoft::WRL::ComPtr<ID3D11DeviceContext> context;
            Microsoft::WRL::ComPtr<ID3D11Buffer> dflight;
            Microsoft::WRL::ComPtr<ID3D11Buffer> stereo;
            Microsoft::WRL::ComPtr<ID3D11Buffer> camera;
            std::uint8_t readyMask{};
            std::array<FocusShadowRegister,
                kFocusShadowDFLightRegisterCount>
                dflightValues{};
            std::array<FocusShadowRegister,
                kFocusShadowStereoRegisterCount>
                stereoValues{};
            std::array<FocusShadowRegister,
                kFocusShadowCameraRegisterCount>
                cameraValues{};
        };

        CaptureResources captureResources;
        std::atomic<CapturePhase> capturePhase{ CapturePhase::idle };
        std::atomic_flag captureWriter = ATOMIC_FLAG_INIT;
        std::atomic_uint64_t captureAttempts{};
        std::atomic_uint64_t pendingMaps{};
        std::atomic_uint32_t captureResult{};
        std::atomic_bool captureCopyIssued{};
        std::atomic_bool captureValid{};
        std::array<std::atomic_uint32_t,
            kFocusShadowDFLightRegisterCount * kRegisterComponentCount>
            capturedDFLightBits{};
        std::array<std::atomic_uint32_t,
            kFocusShadowStereoRegisterCount * kRegisterComponentCount>
            capturedStereoBits{};
        std::array<std::atomic_uint32_t,
            kFocusShadowCameraRegisterCount * kRegisterComponentCount>
            capturedCameraBits{};

        [[nodiscard]] bool validConstantBuffer(
            ID3D11Buffer* buffer,
            const UINT requiredBytes,
            D3D11_BUFFER_DESC& description) noexcept
        {
            if (!buffer) {
                return false;
            }
            buffer->GetDesc(&description);
            // Bethesda can bind a backing allocation larger than the range
            // declared by this shader. The shader still addresses the
            // declared prefix, so require that complete window while staging
            // the source allocation at its native ByteWidth.
            return description.ByteWidth >= requiredBytes &&
                (description.BindFlags & D3D11_BIND_CONSTANT_BUFFER) != 0;
        }

        [[nodiscard]] HRESULT createStagingBuffer(
            ID3D11Device* device,
            const UINT byteWidth,
            Microsoft::WRL::ComPtr<ID3D11Buffer>& output) noexcept
        {
            if (!device) {
                return E_POINTER;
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
            if (SUCCEEDED(result) && !output) {
                return E_POINTER;
            }
            return result;
        }

        template <std::size_t RegisterCount>
        [[nodiscard]] HRESULT mapStagingBuffer(
            ID3D11DeviceContext* context,
            ID3D11Buffer* staging,
            std::array<FocusShadowRegister, RegisterCount>& output) noexcept
        {
            if (!context || !staging) {
                return E_POINTER;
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
            std::memcpy(output.data(), mapped.pData, sizeof(output));
            context->Unmap(staging, 0);
            return S_OK;
        }

        template <std::size_t RegisterCount>
        [[nodiscard]] bool finiteRegisters(
            const std::array<FocusShadowRegister, RegisterCount>& values,
            const std::initializer_list<std::size_t> registers) noexcept
        {
            for (const auto registerIndex : registers) {
                if (registerIndex >= values.size()) {
                    return false;
                }
                for (const auto value : values[registerIndex]) {
                    if (!std::isfinite(value)) {
                        return false;
                    }
                }
            }
            return true;
        }

        [[nodiscard]] bool validCapture(
            const CaptureResources& resources) noexcept
        {
            const auto layer = resources.dflightValues[11][1];
            const auto roundedLayer = std::round(layer);
            if (!std::isfinite(layer) || roundedLayer != layer ||
                layer < 0.0f || layer > 3.0f) {
                return false;
            }
            const auto layerRegister =
                static_cast<std::size_t>(38 + roundedLayer);
            if (!finiteRegisters(
                    resources.dflightValues,
                    { 0, 11, 13, 14, 15, 25, 26, 27, 37,
                        layerRegister, 42, 45 }) ||
                !finiteRegisters(resources.stereoValues, { 0 }) ||
                !finiteRegisters(
                    resources.cameraValues,
                    { 32, 33, 34, 35, 36, 37, 38, 39 })) {
                return false;
            }

            float projectionMagnitude{};
            for (const auto registerIndex :
                 { std::size_t{ 13 }, std::size_t{ 14 }, std::size_t{ 15 },
                     std::size_t{ 25 }, std::size_t{ 26 },
                     std::size_t{ 27 } }) {
                for (const auto value : resources.dflightValues[registerIndex]) {
                    projectionMagnitude += std::abs(value);
                }
            }
            return projectionMagnitude > 0.0f;
        }

        template <std::size_t RegisterCount>
        void publishRegisters(
            const std::array<FocusShadowRegister, RegisterCount>& values,
            std::array<std::atomic_uint32_t,
                RegisterCount * kRegisterComponentCount>& output) noexcept
        {
            for (std::size_t registerIndex = 0;
                 registerIndex < RegisterCount;
                 ++registerIndex) {
                for (std::size_t component = 0;
                     component < kRegisterComponentCount;
                     ++component) {
                    output[registerIndex * kRegisterComponentCount + component]
                        .store(
                            std::bit_cast<std::uint32_t>(
                                values[registerIndex][component]),
                            std::memory_order_relaxed);
                }
            }
        }

        template <std::size_t RegisterCount>
        void readRegisters(
            const std::array<std::atomic_uint32_t,
                RegisterCount * kRegisterComponentCount>& source,
            std::array<FocusShadowRegister, RegisterCount>& output) noexcept
        {
            for (std::size_t registerIndex = 0;
                 registerIndex < RegisterCount;
                 ++registerIndex) {
                for (std::size_t component = 0;
                     component < kRegisterComponentCount;
                     ++component) {
                    output[registerIndex][component] = std::bit_cast<float>(
                        source[registerIndex * kRegisterComponentCount +
                               component]
                            .load(std::memory_order_relaxed));
                }
            }
        }

        void failCapture(const HRESULT result) noexcept
        {
            captureResult.store(
                static_cast<std::uint32_t>(result),
                std::memory_order_relaxed);
            capturePhase.store(CapturePhase::failed, std::memory_order_release);
        }

        void issueCapture(ID3D11DeviceContext* context) noexcept
        {
            if (context->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE) {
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

            D3D11_BUFFER_DESC dflightDescription{};
            D3D11_BUFFER_DESC stereoDescription{};
            D3D11_BUFFER_DESC cameraDescription{};
            if (!validConstantBuffer(
                    nativeDFLight.Get(),
                    kDFLightConstantBufferBytes,
                    dflightDescription) ||
                !validConstantBuffer(
                    nativeStereo.Get(),
                    kStereoConstantBufferBytes,
                    stereoDescription) ||
                !validConstantBuffer(
                    nativeCamera.Get(),
                    kCameraConstantBufferBytes,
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

            auto result = createStagingBuffer(
                device.Get(),
                dflightDescription.ByteWidth,
                captureResources.dflight);
            if (FAILED(result)) {
                failCapture(result);
                return;
            }
            result = createStagingBuffer(
                device.Get(),
                stereoDescription.ByteWidth,
                captureResources.stereo);
            if (FAILED(result)) {
                failCapture(result);
                return;
            }
            result = createStagingBuffer(
                device.Get(),
                cameraDescription.ByteWidth,
                captureResources.camera);
            if (FAILED(result)) {
                failCapture(result);
                return;
            }

            captureResources.context = context;
            captureResources.readyMask = 0;
            context->CopyResource(
                captureResources.dflight.Get(), nativeDFLight.Get());
            context->CopyResource(
                captureResources.stereo.Get(), nativeStereo.Get());
            context->CopyResource(
                captureResources.camera.Get(), nativeCamera.Get());
            captureCopyIssued.store(true, std::memory_order_relaxed);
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
            std::array<FocusShadowRegister, RegisterCount>& output,
            const std::uint8_t readyBit) noexcept
        {
            if ((captureResources.readyMask & readyBit) != 0) {
                return true;
            }
            const auto result = mapStagingBuffer(context, staging, output);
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
            captureResources.readyMask |= readyBit;
            return true;
        }

        void pollCapture(ID3D11DeviceContext* context) noexcept
        {
            if (captureResources.context.Get() != context) {
                return;
            }
            (void)pollBuffer(
                context,
                captureResources.dflight.Get(),
                captureResources.dflightValues,
                0b001);
            if (capturePhase.load(std::memory_order_relaxed) ==
                CapturePhase::failed) {
                return;
            }
            (void)pollBuffer(
                context,
                captureResources.stereo.Get(),
                captureResources.stereoValues,
                0b010);
            if (capturePhase.load(std::memory_order_relaxed) ==
                CapturePhase::failed) {
                return;
            }
            (void)pollBuffer(
                context,
                captureResources.camera.Get(),
                captureResources.cameraValues,
                0b100);
            if (capturePhase.load(std::memory_order_relaxed) ==
                    CapturePhase::failed ||
                captureResources.readyMask != kAllBuffersReady) {
                return;
            }

            publishRegisters(
                captureResources.dflightValues,
                capturedDFLightBits);
            publishRegisters(
                captureResources.stereoValues,
                capturedStereoBits);
            publishRegisters(
                captureResources.cameraValues,
                capturedCameraBits);
            captureValid.store(
                validCapture(captureResources),
                std::memory_order_relaxed);
            captureResult.store(
                static_cast<std::uint32_t>(S_OK),
                std::memory_order_relaxed);
            capturePhase.store(
                CapturePhase::complete,
                std::memory_order_release);
        }
    }

    void advanceFocusShadowCapture(ID3D11DeviceContext* context) noexcept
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
        captureAttempts.fetch_add(1, std::memory_order_relaxed);
        phase = capturePhase.load(std::memory_order_relaxed);
        if (phase == CapturePhase::idle) {
            issueCapture(context);
        } else if (phase == CapturePhase::copyIssued) {
            pollCapture(context);
        }
        captureWriter.clear(std::memory_order_release);
    }

    FocusShadowCaptureSnapshot focusShadowCaptureSnapshot() noexcept
    {
        FocusShadowCaptureSnapshot output;
        const auto phase = capturePhase.load(std::memory_order_acquire);
        output.copyIssued =
            captureCopyIssued.load(std::memory_order_relaxed);
        output.complete = phase == CapturePhase::complete;
        output.failed = phase == CapturePhase::failed;
        output.valid = captureValid.load(std::memory_order_relaxed);
        output.attempts = captureAttempts.load(std::memory_order_relaxed);
        output.pendingMaps = pendingMaps.load(std::memory_order_relaxed);
        output.result = captureResult.load(std::memory_order_relaxed);
        if (output.complete) {
            readRegisters(capturedDFLightBits, output.dflight);
            readRegisters(capturedStereoBits, output.stereo);
            readRegisters(capturedCameraBits, output.camera);
        }
        return output;
    }
}

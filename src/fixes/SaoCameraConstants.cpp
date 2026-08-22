#include "PCH.h"

#include "fixes/SaoCameraConstants.h"

#include "support/Logger.h"

#include <d3d11.h>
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

        constexpr std::uintptr_t kSaoSetupRva = 0x028863D0;
        constexpr std::uintptr_t kCameraFromContextOffset = 0x60;
        constexpr std::uintptr_t kCameraWorldRotationOffset = 0x70;
        constexpr std::uintptr_t kCameraStereoFrustaOffset = 0x1A0;
        constexpr std::uintptr_t kCameraEyeCountOffset = 0x208;
        constexpr UINT kSaoSceneCameraComputeSlot = 1;

        constexpr std::array<std::uint8_t, 24> kSaoSetupEntry{
            0x48, 0x8B, 0xC4,
            0x48, 0x89, 0x58, 0x08,
            0x48, 0x89, 0x68, 0x10,
            0x48, 0x89, 0x70, 0x18,
            0x57,
            0x41, 0x54,
            0x41, 0x55,
            0x41, 0x56,
            0x41, 0x57,
        };

        using SaoSetupFunction = std::uint64_t(__fastcall*)(
            void* effect,
            void* passResources,
            void* renderContext);

        struct alignas(16) CameraRotationConstants final
        {
            std::array<std::array<float, 4>, 3> worldToView{};
            std::array<std::array<float, 4>, 3> viewToWorld{};
        };
        static_assert(sizeof(CameraRotationConstants) == 96);

        struct CameraCapture final
        {
            CameraRotationConstants constants;
            std::uintptr_t camera{};
            std::uint64_t generation{};
        };

        std::uintptr_t moduleBase{};
        void* hookTarget{};
        SaoSetupFunction originalSaoSetup{};
        std::atomic_bool hookInstalled{};
        std::atomic_uint64_t captures{};
        std::atomic_uint64_t rejectedCaptures{};
        std::atomic_uint64_t bindings{};
        std::atomic_uint64_t fallbacks{};
        std::atomic_flag firstCaptureLogged = ATOMIC_FLAG_INIT;
        std::atomic_flag firstBindingLogged = ATOMIC_FLAG_INIT;
        std::atomic_flag firstFallbackLogged = ATOMIC_FLAG_INIT;
        thread_local CameraCapture currentCapture{};

        [[nodiscard]] bool readableRange(
            const void* address,
            const std::size_t size) noexcept
        {
            if (!address || size == 0) {
                return false;
            }
            MEMORY_BASIC_INFORMATION information{};
            if (VirtualQuery(address, &information, sizeof(information)) == 0 ||
                information.State != MEM_COMMIT ||
                (information.Protect & (PAGE_GUARD | PAGE_NOACCESS)) != 0) {
                return false;
            }
            const auto begin = reinterpret_cast<std::uintptr_t>(address);
            const auto regionBegin =
                reinterpret_cast<std::uintptr_t>(information.BaseAddress);
            const auto regionEnd = regionBegin + information.RegionSize;
            return begin >= regionBegin && begin <= regionEnd &&
                size <= regionEnd - begin;
        }

        [[nodiscard]] bool executableRange(
            const void* address,
            const std::size_t size) noexcept
        {
            if (!readableRange(address, size)) {
                return false;
            }
            MEMORY_BASIC_INFORMATION information{};
            (void)VirtualQuery(address, &information, sizeof(information));
            constexpr DWORD executableMask = PAGE_EXECUTE |
                PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE |
                PAGE_EXECUTE_WRITECOPY;
            return (information.Protect & executableMask) != 0;
        }

        [[nodiscard]] float dot3(
            const std::array<float, 4>& left,
            const std::array<float, 4>& right) noexcept
        {
            return left[0] * right[0] + left[1] * right[1] +
                left[2] * right[2];
        }

        [[nodiscard]] bool validRotation(
            const std::array<std::array<float, 4>, 3>& rotation) noexcept
        {
            for (const auto& row : rotation) {
                if (!std::isfinite(row[0]) || !std::isfinite(row[1]) ||
                    !std::isfinite(row[2])) {
                    return false;
                }
                const auto lengthSquared = dot3(row, row);
                if (lengthSquared < 0.98F || lengthSquared > 1.02F) {
                    return false;
                }
            }
            if (std::abs(dot3(rotation[0], rotation[1])) > 0.02F ||
                std::abs(dot3(rotation[0], rotation[2])) > 0.02F ||
                std::abs(dot3(rotation[1], rotation[2])) > 0.02F) {
                return false;
            }
            const auto determinant =
                rotation[0][0] *
                    (rotation[1][1] * rotation[2][2] -
                     rotation[1][2] * rotation[2][1]) -
                rotation[0][1] *
                    (rotation[1][0] * rotation[2][2] -
                     rotation[1][2] * rotation[2][0]) +
                rotation[0][2] *
                    (rotation[1][0] * rotation[2][1] -
                     rotation[1][1] * rotation[2][0]);
            return determinant > 0.98F && determinant < 1.02F;
        }

        void captureCameraRotation(void* renderContext) noexcept
        {
            std::uintptr_t camera{};
            std::uintptr_t stereoFrusta{};
            std::uint32_t eyeCount{};
            std::array<std::array<float, 4>, 3> viewToWorld{};
            const auto contextAddress =
                reinterpret_cast<std::uintptr_t>(renderContext);
            if (!contextAddress) {
                rejectedCaptures.fetch_add(1, std::memory_order_relaxed);
                return;
            }
            // The original function has already returned after dereferencing
            // this exact R8+0x60 camera and its +0x1A0 stereo frusta. Reusing
            // those proven-live addresses avoids VirtualQuery in every SAO
            // pass while retaining value/shape validation below.
            std::memcpy(
                &camera,
                reinterpret_cast<const void*>(
                    contextAddress + kCameraFromContextOffset),
                sizeof(camera));
            if (!camera) {
                rejectedCaptures.fetch_add(1, std::memory_order_relaxed);
                return;
            }
            std::memcpy(
                &stereoFrusta,
                reinterpret_cast<const void*>(
                    camera + kCameraStereoFrustaOffset),
                sizeof(stereoFrusta));
            std::memcpy(
                &eyeCount,
                reinterpret_cast<const void*>(
                    camera + kCameraEyeCountOffset),
                sizeof(eyeCount));
            std::memcpy(
                &viewToWorld,
                reinterpret_cast<const void*>(
                    camera + kCameraWorldRotationOffset),
                sizeof(viewToWorld));
            if (!stereoFrusta || eyeCount == 0 || eyeCount > 4 ||
                !validRotation(viewToWorld)) {
                rejectedCaptures.fetch_add(1, std::memory_order_relaxed);
                return;
            }

            if (currentCapture.camera == camera &&
                std::memcmp(
                    currentCapture.constants.viewToWorld.data(),
                    viewToWorld.data(),
                    sizeof(viewToWorld)) == 0) {
                return;
            }

            CameraRotationConstants constants;
            constants.viewToWorld = viewToWorld;
            for (std::size_t row = 0; row < 3; ++row) {
                for (std::size_t column = 0; column < 3; ++column) {
                    constants.worldToView[row][column] =
                        viewToWorld[column][row];
                }
            }
            currentCapture.constants = constants;
            currentCapture.camera = camera;
            ++currentCapture.generation;
            captures.fetch_add(1, std::memory_order_relaxed);
            if (!firstCaptureLogged.test_and_set(
                    std::memory_order_relaxed)) {
                logging::info(
                    "Captured exact raw-SAO producer camera rotation: camera={}, eyes={}, generation={}; no engine camera state was modified.",
                    reinterpret_cast<void*>(camera),
                    eyeCount,
                    currentCapture.generation);
            }
        }

        std::uint64_t __fastcall hookSaoSetup(
            void* effect,
            void* passResources,
            void* renderContext) noexcept
        {
            const auto original = originalSaoSetup;
            if (!original) {
                return 0;
            }
            const auto result = original(
                effect,
                passResources,
                renderContext);
            captureCameraRotation(renderContext);
            return result;
        }

        class CameraBufferCache final
        {
        public:
            [[nodiscard]] ID3D11Buffer* update(
                ID3D11DeviceContext* context) noexcept
            {
                if (!context || currentCapture.generation == 0) {
                    return nullptr;
                }
                ComPtr<ID3D11Device> device;
                context->GetDevice(device.ReleaseAndGetAddressOf());
                if (!device) {
                    return nullptr;
                }
                if (device_.Get() != device.Get()) {
                    device_ = device;
                    buffer_.Reset();
                }
                if (!buffer_) {
                    D3D11_BUFFER_DESC description{};
                    description.ByteWidth = sizeof(CameraRotationConstants);
                    description.Usage = D3D11_USAGE_DEFAULT;
                    description.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
                    if (FAILED(device_->CreateBuffer(
                            &description,
                            nullptr,
                            buffer_.ReleaseAndGetAddressOf())) ||
                        !buffer_) {
                        return nullptr;
                    }
                }
                context->UpdateSubresource(
                    buffer_.Get(),
                    0,
                    nullptr,
                    &currentCapture.constants,
                    0,
                    0);
                return buffer_.Get();
            }

        private:
            ComPtr<ID3D11Device> device_;
            ComPtr<ID3D11Buffer> buffer_;
        };

        [[nodiscard]] CameraBufferCache& cameraBufferCache() noexcept
        {
            thread_local CameraBufferCache cache;
            return cache;
        }
    }

    bool installSaoCameraCapture() noexcept
    {
        if (hookInstalled.load(std::memory_order_acquire)) {
            return true;
        }
        moduleBase = reinterpret_cast<std::uintptr_t>(
            GetModuleHandleW(nullptr));
        hookTarget = reinterpret_cast<void*>(moduleBase + kSaoSetupRva);
        if (!moduleBase ||
            !executableRange(hookTarget, kSaoSetupEntry.size()) ||
            std::memcmp(
                hookTarget,
                kSaoSetupEntry.data(),
                kSaoSetupEntry.size()) != 0) {
            logging::critical(
                "SAO camera hook rejected: the exact Fallout4VR 1.2.72 vfunction10 entry did not match live memory.");
            hookTarget = nullptr;
            moduleBase = 0;
            return false;
        }

        void* trampoline{};
        const auto createStatus = MH_CreateHook(
            hookTarget,
            reinterpret_cast<void*>(&hookSaoSetup),
            &trampoline);
        if (createStatus != MH_OK || !executableRange(trampoline, 1)) {
            logging::critical(
                "SAO camera hook creation failed: status={}, trampolineExecutable={}.",
                static_cast<int>(createStatus),
                createStatus == MH_OK && executableRange(trampoline, 1));
            if (createStatus == MH_OK) {
                (void)MH_RemoveHook(hookTarget);
            }
            hookTarget = nullptr;
            moduleBase = 0;
            return false;
        }
        originalSaoSetup = reinterpret_cast<SaoSetupFunction>(trampoline);

        const auto queueStatus = MH_QueueEnableHook(hookTarget);
        auto applyStatus = queueStatus;
        if (queueStatus == MH_OK) {
            applyStatus = MH_ApplyQueued();
        }
        const auto patched = queueStatus == MH_OK &&
            applyStatus == MH_OK &&
            std::memcmp(
                hookTarget,
                kSaoSetupEntry.data(),
                kSaoSetupEntry.size()) != 0;
        if (!patched) {
            logging::critical(
                "SAO camera hook activation failed: queueStatus={}, applyStatus={}, patched={}.",
                static_cast<int>(queueStatus),
                static_cast<int>(applyStatus),
                patched);
            (void)MH_DisableHook(hookTarget);
            (void)MH_RemoveHook(hookTarget);
            originalSaoSetup = nullptr;
            hookTarget = nullptr;
            moduleBase = 0;
            return false;
        }

        hookInstalled.store(true, std::memory_order_release);
        logging::info(
            "Installed exact FO4VR raw-SAO producer-camera hook at RVA 0x{:08X}; only validated camera rotation is captured.",
            kSaoSetupRva);
        return true;
    }

    ScopedSaoCameraConstants::ScopedSaoCameraConstants(
        ID3D11DeviceContext* context,
        const bool enabled) noexcept
    {
        if (!enabled || !context) {
            return;
        }
        context->CSGetConstantBuffers(
            kSaoSceneCameraComputeSlot,
            1,
            &original_);
        auto* selected = cameraBufferCache().update(context);
        context->CSSetConstantBuffers(
            kSaoSceneCameraComputeSlot,
            1,
            &selected);
        context_ = context;
        applied_ = true;
        if (selected) {
            bindings.fetch_add(1, std::memory_order_relaxed);
            if (!firstBindingLogged.test_and_set(
                    std::memory_order_relaxed)) {
                logging::info(
                    "Bound exact SAO-producer camera rotation transactionally at CS b1 for the raw-AO dispatch.");
            }
        } else {
            fallbacks.fetch_add(1, std::memory_order_relaxed);
            if (!firstFallbackLogged.test_and_set(
                    std::memory_order_relaxed)) {
                logging::warn(
                    "Exact SAO-producer camera rotation was unavailable; CS b1 was cleared and corrected screen-space SAO remains active.");
            }
        }
    }

    ScopedSaoCameraConstants::~ScopedSaoCameraConstants() noexcept
    {
        if (!applied_ || !context_) {
            return;
        }
        context_->CSSetConstantBuffers(
            kSaoSceneCameraComputeSlot,
            1,
            &original_);
        if (original_) {
            original_->Release();
        }
    }

    SaoCameraConstantsSnapshot saoCameraConstantsSnapshot() noexcept
    {
        return {
            .hookInstalled = hookInstalled.load(std::memory_order_acquire),
            .captures = captures.load(std::memory_order_relaxed),
            .rejectedCaptures = rejectedCaptures.load(
                std::memory_order_relaxed),
            .bindings = bindings.load(std::memory_order_relaxed),
            .fallbacks = fallbacks.load(std::memory_order_relaxed),
        };
    }
}

#include "PCH.h"

#include "fixes/SaoTemporalReprojection.h"

#include "support/Logger.h"

#include <d3d11.h>
#include <wrl/client.h>

#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <limits>

namespace gpfix::fixes
{
    namespace
    {
        using Microsoft::WRL::ComPtr;

        constexpr std::uintptr_t kSaoSetupRva = 0x028863D0;
        constexpr std::uintptr_t kSaoFramePhaseOffset = 0x110;
        constexpr std::uintptr_t kCameraFromContextOffset = 0x60;
        constexpr std::uintptr_t kCameraWorldRotationOffset = 0x70;
        constexpr std::uintptr_t kCameraWorldTranslationOffset = 0xA0;
        constexpr std::uintptr_t kCameraStereoFrustaOffset = 0x1A0;
        constexpr std::uintptr_t kCameraEyeCountOffset = 0x208;
        constexpr UINT kReprojectionComputeSlot = 1;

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

        struct CameraTransform final
        {
            std::array<std::array<float, 4>, 3> rotation{};
            std::array<float, 4> translation{};
        };

        struct alignas(16) ReprojectionConstants final
        {
            std::array<std::array<float, 4>, 3> currentToPrevious{};
            std::array<float, 4> translationAndAvailability{};
        };
        static_assert(sizeof(ReprojectionConstants) == 64);

        struct CameraHistory final
        {
            CameraTransform current;
            CameraTransform previous;
            std::uintptr_t camera{};
            std::uint32_t phase{ (std::numeric_limits<std::uint32_t>::max)() };
            bool currentAvailable{};
            bool previousAvailable{};
        };

        std::uintptr_t moduleBase{};
        void* hookTarget{};
        SaoSetupFunction originalSaoSetup{};
        std::atomic_bool hookInstalled{};
        std::atomic_uint64_t frameCaptures{};
        std::atomic_uint64_t rejectedCaptures{};
        std::atomic_uint64_t bindings{};
        std::atomic_uint64_t fallbacks{};
        std::atomic_flag firstFrameLogged = ATOMIC_FLAG_INIT;
        std::atomic_flag firstHistoryLogged = ATOMIC_FLAG_INIT;
        std::atomic_flag firstFallbackLogged = ATOMIC_FLAG_INIT;
        thread_local CameraHistory cameraHistory{};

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

        [[nodiscard]] bool validTransform(
            const CameraTransform& transform) noexcept
        {
            for (const auto value : transform.translation) {
                if (!std::isfinite(value)) {
                    return false;
                }
            }
            for (const auto& row : transform.rotation) {
                if (!std::isfinite(row[0]) || !std::isfinite(row[1]) ||
                    !std::isfinite(row[2])) {
                    return false;
                }
                const auto lengthSquared = dot3(row, row);
                if (lengthSquared < 0.98F || lengthSquared > 1.02F) {
                    return false;
                }
            }
            if (std::abs(dot3(
                    transform.rotation[0], transform.rotation[1])) > 0.02F ||
                std::abs(dot3(
                    transform.rotation[0], transform.rotation[2])) > 0.02F ||
                std::abs(dot3(
                    transform.rotation[1], transform.rotation[2])) > 0.02F) {
                return false;
            }
            const auto& r = transform.rotation;
            const auto determinant =
                r[0][0] * (r[1][1] * r[2][2] - r[1][2] * r[2][1]) -
                r[0][1] * (r[1][0] * r[2][2] - r[1][2] * r[2][0]) +
                r[0][2] * (r[1][0] * r[2][1] - r[1][1] * r[2][0]);
            return determinant > 0.98F && determinant < 1.02F;
        }

        void captureFrame(
            void* effect,
            void* renderContext) noexcept
        {
            if (!effect || !renderContext) {
                rejectedCaptures.fetch_add(1, std::memory_order_relaxed);
                return;
            }
            std::uintptr_t camera{};
            std::uintptr_t stereoFrusta{};
            std::uint32_t eyeCount{};
            std::uint32_t phase{};
            CameraTransform transform;
            const auto effectAddress =
                reinterpret_cast<std::uintptr_t>(effect);
            const auto contextAddress =
                reinterpret_cast<std::uintptr_t>(renderContext);
            std::memcpy(
                &phase,
                reinterpret_cast<const void*>(
                    effectAddress + kSaoFramePhaseOffset),
                sizeof(phase));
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
                &transform.rotation,
                reinterpret_cast<const void*>(
                    camera + kCameraWorldRotationOffset),
                sizeof(transform.rotation));
            std::memcpy(
                transform.translation.data(),
                reinterpret_cast<const void*>(
                    camera + kCameraWorldTranslationOffset),
                sizeof(float) * 3);
            if (!stereoFrusta || eyeCount == 0 || eyeCount > 4 ||
                phase > 1 || !validTransform(transform)) {
                rejectedCaptures.fetch_add(1, std::memory_order_relaxed);
                return;
            }

            if (!cameraHistory.currentAvailable) {
                cameraHistory.current = transform;
                cameraHistory.camera = camera;
                cameraHistory.phase = phase;
                cameraHistory.currentAvailable = true;
                frameCaptures.fetch_add(1, std::memory_order_relaxed);
            } else if (cameraHistory.camera != camera ||
                       cameraHistory.phase != phase) {
                cameraHistory.previous = cameraHistory.current;
                cameraHistory.previousAvailable =
                    cameraHistory.camera == camera;
                cameraHistory.current = transform;
                cameraHistory.camera = camera;
                cameraHistory.phase = phase;
                frameCaptures.fetch_add(1, std::memory_order_relaxed);
            } else {
                cameraHistory.current = transform;
            }

            if (!firstFrameLogged.test_and_set(
                    std::memory_order_relaxed)) {
                logging::info(
                    "Captured exact SAO frame camera transform: camera={}, eyes={}, phase={}; existing raw-AO history will be reprojected without changing the five-sample estimator.",
                    reinterpret_cast<void*>(camera),
                    eyeCount,
                    phase);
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
            captureFrame(effect, renderContext);
            return result;
        }

        [[nodiscard]] bool makeReprojectionConstants(
            ReprojectionConstants& constants) noexcept
        {
            constants = {};
            if (!cameraHistory.currentAvailable ||
                !cameraHistory.previousAvailable) {
                return false;
            }
            const auto& current = cameraHistory.current;
            const auto& previous = cameraHistory.previous;
            for (std::size_t row = 0; row < 3; ++row) {
                for (std::size_t column = 0; column < 3; ++column) {
                    for (std::size_t worldAxis = 0;
                         worldAxis < 3;
                         ++worldAxis) {
                        constants.currentToPrevious[row][column] +=
                            previous.rotation[worldAxis][row] *
                            current.rotation[worldAxis][column];
                    }
                }
            }
            const std::array worldTranslation{
                current.translation[0] - previous.translation[0],
                current.translation[1] - previous.translation[1],
                current.translation[2] - previous.translation[2],
            };
            for (std::size_t row = 0; row < 3; ++row) {
                constants.translationAndAvailability[row] =
                    previous.rotation[0][row] * worldTranslation[0] +
                    previous.rotation[1][row] * worldTranslation[1] +
                    previous.rotation[2][row] * worldTranslation[2];
            }
            constants.translationAndAvailability[3] = 1.0F;
            return true;
        }

        class ReprojectionBufferCache final
        {
        public:
            [[nodiscard]] ID3D11Buffer* update(
                ID3D11DeviceContext* context) noexcept
            {
                ReprojectionConstants constants;
                if (!context || !makeReprojectionConstants(constants)) {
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
                    description.ByteWidth = sizeof(ReprojectionConstants);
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
                    &constants,
                    0,
                    0);
                return buffer_.Get();
            }

        private:
            ComPtr<ID3D11Device> device_;
            ComPtr<ID3D11Buffer> buffer_;
        };

        [[nodiscard]] ReprojectionBufferCache& bufferCache() noexcept
        {
            thread_local ReprojectionBufferCache cache;
            return cache;
        }
    }

    bool installSaoTemporalReprojectionCapture() noexcept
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
                "SAO temporal hook rejected: exact Fallout4VR 1.2.72 vfunction10 entry mismatch.");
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
            if (createStatus == MH_OK) {
                (void)MH_RemoveHook(hookTarget);
            }
            logging::critical(
                "SAO temporal hook creation failed: status={}.",
                static_cast<int>(createStatus));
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
            (void)MH_DisableHook(hookTarget);
            (void)MH_RemoveHook(hookTarget);
            originalSaoSetup = nullptr;
            hookTarget = nullptr;
            moduleBase = 0;
            logging::critical(
                "SAO temporal hook activation failed: queue={}, apply={}, patched={}.",
                static_cast<int>(queueStatus),
                static_cast<int>(applyStatus),
                patched);
            return false;
        }
        hookInstalled.store(true, std::memory_order_release);
        logging::info(
            "Installed exact SAO frame-transform capture at RVA 0x{:08X}; current AO sampling remains unchanged.",
            kSaoSetupRva);
        return true;
    }

    ScopedSaoTemporalReprojection::ScopedSaoTemporalReprojection(
        ID3D11DeviceContext* context,
        const bool enabled) noexcept
    {
        if (!enabled || !context) {
            return;
        }
        context->CSGetConstantBuffers(
            kReprojectionComputeSlot,
            1,
            &original_);
        auto* selected = bufferCache().update(context);
        context->CSSetConstantBuffers(
            kReprojectionComputeSlot,
            1,
            &selected);
        context_ = context;
        applied_ = true;
        if (selected) {
            bindings.fetch_add(1, std::memory_order_relaxed);
            if (!firstHistoryLogged.test_and_set(
                    std::memory_order_relaxed)) {
                logging::info(
                    "Bound exact current-to-previous SAO camera transform at CS b1; t2 AO/depth history now owns stable static receivers.");
            }
        } else {
            fallbacks.fetch_add(1, std::memory_order_relaxed);
            if (!firstFallbackLogged.test_and_set(
                    std::memory_order_relaxed)) {
                logging::warn(
                    "Previous SAO camera transform unavailable; CS b1 was cleared and the stereo-correct motion-vector baseline remains active.");
            }
        }
    }

    ScopedSaoTemporalReprojection::~ScopedSaoTemporalReprojection() noexcept
    {
        if (!applied_ || !context_) {
            return;
        }
        context_->CSSetConstantBuffers(
            kReprojectionComputeSlot,
            1,
            &original_);
        if (original_) {
            original_->Release();
        }
    }

    SaoTemporalReprojectionSnapshot saoTemporalReprojectionSnapshot() noexcept
    {
        return {
            .hookInstalled = hookInstalled.load(std::memory_order_acquire),
            .frameCaptures = frameCaptures.load(std::memory_order_relaxed),
            .rejectedCaptures = rejectedCaptures.load(
                std::memory_order_relaxed),
            .bindings = bindings.load(std::memory_order_relaxed),
            .fallbacks = fallbacks.load(std::memory_order_relaxed),
        };
    }
}

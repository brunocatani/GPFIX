#include "PCH.h"

#include "diagnostics/FocusShadowCapture.h"
#include "diagnostics/ShadowPhase0Profiler.h"
#include "fixes/FocusShadowResourceFix.h"
#include "support/Logger.h"

#include <d3d11.h>
#include <dxgi.h>
#include <intrin.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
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
        constexpr UINT kAlternateShadowMapResourceSlot = 4;
        constexpr UINT kShadowMapResourceSlot = 5;
        static_assert(
            kSceneDepthResourceSlot + 1 ==
                kAlternateShadowMapResourceSlot &&
            kAlternateShadowMapResourceSlot + 1 ==
            kShadowMapResourceSlot);
        constexpr UINT kDFLightConstantBufferBytes =
            kFocusShadowDFLightRegisterCount * sizeof(FocusShadowRegister);
        constexpr UINT kStereoConstantBufferBytes =
            kFocusShadowStereoRegisterCount * sizeof(FocusShadowRegister);
        constexpr UINT kCameraConstantBufferBytes =
            kFocusShadowCameraRegisterCount * sizeof(FocusShadowRegister);
        constexpr std::uint8_t kAllBuffersReady = 0b111;
        constexpr std::uint32_t kExecutionsBetweenFrames = 12;
        constexpr std::size_t kTrackedShadowMapCount = 8;
        constexpr std::size_t kTrackedShadowTextureCount = 16;
        constexpr std::size_t kPendingFocusTaskCount = 64;
        constexpr std::uintptr_t kFocusShadowProducerRva = 0x29126C0;
        constexpr std::uintptr_t kFocusShadowQueueRva = 0x28BC4B0;
        constexpr std::uintptr_t kFocusShadowTaskPrepareRva = 0x28AAC40;
        constexpr std::uintptr_t kFocusShadowTaskExecuteRva = 0x28CB530;
        constexpr std::uintptr_t kFocusShadowMapPublishRva = 0x2912500;
        constexpr std::uintptr_t kFocusShadowMapTaskExecuteRva = 0x28CB6C0;
        constexpr std::uintptr_t kFocusShadowSetQueueReturnRva = 0x28480E9;
        constexpr std::uintptr_t kFocusShadowClearQueueReturnRva = 0x284810B;
        constexpr std::uintptr_t kRenderBatchDescriptorOffset = 0x480;
        constexpr std::uintptr_t kRenderPassFlagsOffset = 0x48;
        constexpr std::array<std::uint8_t, 24>
            kFocusShadowProducerEntry{
                0x48, 0x8B, 0xC4,
                0x48, 0x89, 0x58, 0x10,
                0x48, 0x89, 0x70, 0x18,
                0x48, 0x89, 0x78, 0x20,
                0x55,
                0x41, 0x54,
                0x41, 0x55,
                0x41, 0x56,
                0x41, 0x57,
            };
        constexpr std::array<std::uint8_t, 26>
            kFocusShadowQueueEntry{
                0x48, 0x89, 0x5C, 0x24, 0x08,
                0x48, 0x89, 0x6C, 0x24, 0x10,
                0x48, 0x89, 0x74, 0x24, 0x18,
                0x48, 0x89, 0x7C, 0x24, 0x20,
                0x41, 0x56,
                0x48, 0x83, 0xEC, 0x20,
            };
        constexpr std::array<std::uint8_t, 17>
            kFocusShadowTaskPrepareEntry{
                0x40, 0x53,
                0x48, 0x83, 0xEC, 0x30,
                0x48, 0x8B, 0xD9,
                0x48, 0x8B, 0xD1,
                0x48, 0x8D, 0x4C, 0x24, 0x20,
            };
        constexpr std::array<std::uint8_t, 13>
            kFocusShadowTaskExecuteEntry{
                0x40, 0x53,
                0x48, 0x83, 0xEC, 0x20,
                0x48, 0x8B, 0x59, 0x08,
                0x48, 0x8B, 0xCB,
            };
        constexpr std::array<std::uint8_t, 17>
            kFocusShadowMapPublishEntry{
                0x48, 0x89, 0x5C, 0x24, 0x08,
                0x57,
                0x48, 0x83, 0xEC, 0x20,
                0x48, 0x8B, 0x99, 0x98, 0x01, 0x00, 0x00,
            };
        constexpr std::array<std::uint8_t, 17>
            kFocusShadowMapTaskExecuteEntry{
                0x40, 0x53,
                0x48, 0x83, 0xEC, 0x20,
                0x48, 0x8B, 0x59, 0x08,
                0x0F, 0xB6, 0x51, 0x10,
                0x48, 0x8B, 0xCB,
            };
        static_assert(
            kFocusShadowTaskPrepareEntry[0] == 0x40 &&
            kFocusShadowTaskPrepareEntry[1] == 0x53 &&
            kFocusShadowTaskExecuteEntry[0] == 0x40 &&
            kFocusShadowTaskExecuteEntry[1] == 0x53 &&
            kFocusShadowMapPublishEntry[0] == 0x48 &&
            kFocusShadowMapPublishEntry[5] == 0x57 &&
            kFocusShadowMapTaskExecuteEntry[0] == 0x40 &&
            kFocusShadowMapTaskExecuteEntry[1] == 0x53);

        struct NativeEntryIdentity
        {
            bool executable{};
            bool matches{};
            std::array<std::uint64_t, 4> liveWords{};
        };

        [[nodiscard]] bool executableRange(
            const void* address,
            std::size_t size) noexcept;

        [[nodiscard]] NativeEntryIdentity inspectNativeEntry(
            const void* target,
            const std::uint8_t* expected,
            const std::size_t size) noexcept
        {
            NativeEntryIdentity identity{};
            identity.executable = executableRange(target, size);
            if (!identity.executable) {
                return identity;
            }
            std::memcpy(
                identity.liveWords.data(),
                target,
                (std::min)(size, sizeof(identity.liveWords)));
            identity.matches = std::memcmp(target, expected, size) == 0;
            return identity;
        }

        using FocusShadowProducerFunction = void(__fastcall*)(
            std::uintptr_t,
            const float*,
            const float*,
            std::uintptr_t);
        using FocusShadowQueueFunction = void(__fastcall*)(
            std::uintptr_t,
            std::uintptr_t,
            std::uintptr_t*,
            std::uint8_t);
        using FocusShadowTaskPrepareFunction = void(__fastcall*)(
            std::uintptr_t);
        using FocusShadowTaskExecuteFunction = void(__fastcall*)(
            std::uintptr_t);
        using FocusShadowMapPublishFunction = void(__fastcall*)(
            std::uintptr_t);
        using FocusShadowMapTaskExecuteFunction = void(__fastcall*)(
            std::uintptr_t);

        enum class CapturePhase : std::uint8_t
        {
            idle,
            copyIssued,
            cooldown,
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
            std::uint64_t executionOrdinal{};
            FocusShadowDrawCall draw{};
            FocusShadowVertexShaderBinding vertexShader{};
            FocusShadowResourceBinding sceneDepth{};
            FocusShadowResourceBinding shadowMap{};
            FocusShadowResourceBinding alternateShadowMap{};
            FocusShadowDepthTarget recentDepthTarget{};
            FocusShadowDepthTarget sceneDepthTarget{};
            FocusShadowDepthTarget shadowMapDepthTarget{};
            std::array<FocusShadowDepthSlice,
                kFocusShadowArraySliceCount>
                shadowMapDepthSlices{};
            FocusShadowProducerSnapshot producer{};
        };

        CaptureResources captureResources;
        std::atomic<CapturePhase> capturePhase{ CapturePhase::idle };
        std::atomic_flag captureWriter = ATOMIC_FLAG_INIT;
        std::atomic_uint64_t captureAttempts{};
        std::atomic_uint64_t pendingMaps{};
        std::atomic_uint32_t captureResult{};
        std::atomic_bool captureCopyIssued{};
        std::atomic_bool captureValid{ true };
        std::atomic_size_t capturedFrameCount{};
        std::uint32_t cooldownExecutions{};
        std::array<FocusShadowCaptureFrame,
            kFocusShadowCaptureFrameCount>
            capturedFrames{};
        std::array<Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>,
            kTrackedShadowMapCount>
            trackedShadowMaps{};
        std::size_t trackedShadowMapCount{};
        std::array<Microsoft::WRL::ComPtr<ID3D11Resource>,
            kTrackedShadowTextureCount>
            trackedShadowTextures{};
        std::size_t trackedShadowTextureCount{};
        std::atomic_flag shadowTextureWriter = ATOMIC_FLAG_INIT;
        std::atomic_flag depthTargetWriter = ATOMIC_FLAG_INIT;
        std::atomic_uint64_t depthTargetSequence{};
        std::atomic_uint64_t depthDrawSequence{};
        std::atomic_uint32_t currentDepthTargetResource{};
        std::atomic_uint32_t currentDepthTargetFirstSlice{};
        std::atomic_uint32_t currentDepthTargetArraySize{};
        FocusShadowDepthTarget latestDepthTarget{};
        std::array<FocusShadowDepthTarget,
            kTrackedShadowTextureCount>
            latestDepthTargetsByResource{};
        std::array<std::array<FocusShadowDepthSlice,
                       kFocusShadowArraySliceCount>,
            kTrackedShadowTextureCount>
            latestDepthSlicesByResource{};
        FocusShadowProducerFunction originalFocusShadowProducer{};
        FocusShadowQueueFunction originalFocusShadowQueue{};
        FocusShadowTaskPrepareFunction originalFocusShadowTaskPrepare{};
        FocusShadowTaskExecuteFunction originalFocusShadowTaskExecute{};
        FocusShadowMapPublishFunction originalFocusShadowMapPublish{};
        FocusShadowMapTaskExecuteFunction originalFocusShadowMapTaskExecute{};
        std::array<void*, 6> focusShadowHookTargets{};
        std::atomic_bool focusShadowCaptureHooksInstalled{};
        std::uintptr_t focusShadowModuleBase{};
        std::atomic_uint64_t focusShadowProducerAttempts{};
        std::atomic_uint64_t focusShadowProducerCaptures{};
        std::atomic_uint64_t currentFocusShadowProducerId{};
        std::atomic_uintptr_t currentFocusShadowEntry{};
        std::atomic_flag focusShadowProducerWriter = ATOMIC_FLAG_INIT;
        FocusShadowProducerSnapshot latestFocusShadowProducer{};

        struct PendingFocusTask
        {
            std::atomic_uintptr_t task{};
            std::uintptr_t descriptor{};
            std::uint64_t producer{};
            FocusShadowTaskKind kind{ FocusShadowTaskKind::unknown };
        };

        struct ActiveFocusTask
        {
            bool active{};
            FocusShadowTaskKind kind{ FocusShadowTaskKind::unknown };
            std::uintptr_t task{};
            std::uintptr_t descriptor{};
            std::uint32_t descriptorFlags{};
            std::uint64_t producer{};
            std::size_t currentTargetPath{ SIZE_MAX };
        };

        std::array<PendingFocusTask, kPendingFocusTaskCount>
            pendingFocusTasks{};
        thread_local FocusShadowTaskKind creatingFocusTask{
            FocusShadowTaskKind::unknown
        };
        thread_local bool creatingFocusMapTask{};
        thread_local ActiveFocusTask activeFocusTask{};
        std::atomic_uint64_t focusQueueCalls{};
        std::atomic_uint64_t focusTasksRegistered{};
        std::atomic_uint64_t focusTasksExecuted{};
        std::atomic_uint64_t focusMapPublishCalls{};
        std::atomic_uint64_t shadowMapTasksExecuted{};
        std::atomic_uint64_t droppedFocusTasks{};
        std::atomic_uint64_t droppedTaskTargetPaths{};
        std::atomic_uint64_t focusTaskDrawsWithoutTarget{};
        std::atomic_flag taskTargetPathWriter = ATOMIC_FLAG_INIT;
        std::array<FocusShadowTaskTargetPath,
            kFocusShadowTaskTargetPathCount>
            taskTargetPaths{};
        std::size_t taskTargetPathCount{};

        [[nodiscard]] bool executableRange(
            const void* address,
            const std::size_t bytes) noexcept
        {
            if (!address || bytes == 0) {
                return false;
            }
            MEMORY_BASIC_INFORMATION information{};
            if (VirtualQuery(
                    address,
                    &information,
                    sizeof(information)) != sizeof(information) ||
                information.State != MEM_COMMIT ||
                (information.Protect & (PAGE_GUARD | PAGE_NOACCESS)) != 0) {
                return false;
            }
            const auto protection = information.Protect & 0xFFu;
            const auto executable = protection == PAGE_EXECUTE ||
                protection == PAGE_EXECUTE_READ ||
                protection == PAGE_EXECUTE_READWRITE ||
                protection == PAGE_EXECUTE_WRITECOPY;
            if (!executable) {
                return false;
            }
            const auto start = reinterpret_cast<std::uintptr_t>(address);
            const auto regionStart = reinterpret_cast<std::uintptr_t>(
                information.BaseAddress);
            if (start < regionStart || start > UINTPTR_MAX - bytes) {
                return false;
            }
            const auto regionEnd = regionStart + information.RegionSize;
            return start + bytes <= regionEnd;
        }

        template <std::size_t Size>
        [[nodiscard]] bool finiteValues(
            const std::array<float, Size>& values) noexcept
        {
            for (const auto value : values) {
                if (!std::isfinite(value)) {
                    return false;
                }
            }
            return true;
        }

        [[nodiscard]] bool validProducerSnapshot(
            const FocusShadowProducerSnapshot& snapshot) noexcept
        {
            if (!finiteValues(snapshot.lightBasis0) ||
                !finiteValues(snapshot.lightBasis1) ||
                !finiteValues(snapshot.currentCameraPosition) ||
                !finiteValues(snapshot.lightPositionA) ||
                !finiteValues(snapshot.lightPositionB) ||
                !std::isfinite(snapshot.lightRange) ||
                snapshot.lightRange <= 0.0F ||
                !finiteValues(snapshot.shadowCameraPosition) ||
                !finiteValues(snapshot.shadowEntryPosition) ||
                !finiteValues(snapshot.shadowEntryExtent)) {
                return false;
            }
            for (const auto& row : snapshot.shadowProjection) {
                if (!finiteValues(row)) {
                    return false;
                }
            }
            return true;
        }

        void __fastcall hookFocusShadowProducer(
            const std::uintptr_t shadowEntry,
            const float* lightBasis0,
            const float* lightBasis1,
            const std::uintptr_t currentCamera) noexcept
        {
            if (!originalFocusShadowProducer) {
                return;
            }
            originalFocusShadowProducer(
                shadowEntry,
                lightBasis0,
                lightBasis1,
                currentCamera);
            currentFocusShadowEntry.store(
                shadowEntry,
                std::memory_order_release);
            const auto phase = capturePhase.load(std::memory_order_acquire);
            if (phase == CapturePhase::complete ||
                phase == CapturePhase::failed) {
                return;
            }
            const auto captureId = focusShadowProducerAttempts.fetch_add(
                1,
                std::memory_order_relaxed) + 1;
            if (!shadowEntry || !lightBasis0 || !lightBasis1 ||
                !currentCamera) {
                return;
            }

            std::uintptr_t focusLight{};
            std::uintptr_t shadowRecord{};
            std::uintptr_t shadowCamera{};
            std::uintptr_t primaryAccumulator{};
            std::uintptr_t secondaryAccumulator{};
            std::memcpy(
                &focusLight,
                reinterpret_cast<const void*>(shadowEntry + 0x1F8),
                sizeof(focusLight));
            std::memcpy(
                &shadowRecord,
                reinterpret_cast<const void*>(shadowEntry + 0x198),
                sizeof(shadowRecord));
            if (!focusLight || !shadowRecord) {
                return;
            }
            std::memcpy(
                &shadowCamera,
                reinterpret_cast<const void*>(shadowRecord + 0x40),
                sizeof(shadowCamera));
            if (!shadowCamera) {
                return;
            }
            std::memcpy(
                &primaryAccumulator,
                reinterpret_cast<const void*>(shadowRecord + 0x50),
                sizeof(primaryAccumulator));
            std::memcpy(
                &secondaryAccumulator,
                reinterpret_cast<const void*>(shadowRecord + 0x58),
                sizeof(secondaryAccumulator));

            FocusShadowProducerSnapshot candidate;
            candidate.available = true;
            candidate.captureId = captureId;
            candidate.shadowEntry = shadowEntry;
            candidate.focusLight = focusLight;
            candidate.shadowRecord = shadowRecord;
            candidate.shadowCamera = shadowCamera;
            candidate.primaryAccumulator = primaryAccumulator;
            candidate.secondaryAccumulator = secondaryAccumulator;
            std::memcpy(
                candidate.lightBasis0.data(),
                lightBasis0,
                sizeof(candidate.lightBasis0));
            std::memcpy(
                candidate.lightBasis1.data(),
                lightBasis1,
                sizeof(candidate.lightBasis1));
            std::memcpy(
                candidate.currentCameraPosition.data(),
                reinterpret_cast<const void*>(currentCamera + 0xA0),
                sizeof(candidate.currentCameraPosition));
            std::memcpy(
                candidate.lightPositionA.data(),
                reinterpret_cast<const void*>(focusLight + 0xA0),
                sizeof(candidate.lightPositionA));
            std::memcpy(
                candidate.lightPositionB.data(),
                reinterpret_cast<const void*>(focusLight + 0xB0),
                sizeof(candidate.lightPositionB));
            std::memcpy(
                &candidate.lightRange,
                reinterpret_cast<const void*>(focusLight + 0xBC),
                sizeof(candidate.lightRange));
            std::memcpy(
                candidate.shadowCameraPosition.data(),
                reinterpret_cast<const void*>(shadowCamera + 0x60),
                sizeof(candidate.shadowCameraPosition));
            std::memcpy(
                candidate.shadowEntryPosition.data(),
                reinterpret_cast<const void*>(shadowEntry + 0xA0),
                sizeof(candidate.shadowEntryPosition));
            std::memcpy(
                candidate.shadowEntryExtent.data(),
                reinterpret_cast<const void*>(shadowEntry + 0xAC),
                sizeof(candidate.shadowEntryExtent));
            std::memcpy(
                candidate.shadowProjection.data(),
                reinterpret_cast<const void*>(shadowEntry + 0x60),
                sizeof(candidate.shadowProjection));
            candidate.valid = validProducerSnapshot(candidate);

            if (focusShadowProducerWriter.test_and_set(
                    std::memory_order_acquire)) {
                return;
            }
            latestFocusShadowProducer = candidate;
            currentFocusShadowProducerId.store(
                captureId,
                std::memory_order_release);
            focusShadowProducerCaptures.fetch_add(1, std::memory_order_relaxed);
            focusShadowProducerWriter.clear(std::memory_order_release);
        }

        [[nodiscard]] FocusShadowProducerSnapshot
            focusShadowProducerSnapshot() noexcept
        {
            FocusShadowProducerSnapshot output;
            if (focusShadowProducerWriter.test_and_set(
                    std::memory_order_acquire)) {
                return output;
            }
            output = latestFocusShadowProducer;
            focusShadowProducerWriter.clear(std::memory_order_release);
            return output;
        }

        void __fastcall hookFocusShadowMapPublish(
            const std::uintptr_t shadowEntry) noexcept
        {
            if (!originalFocusShadowMapPublish) {
                return;
            }
            const auto matchedFocusEntry = shadowEntry &&
                shadowEntry == currentFocusShadowEntry.load(
                    std::memory_order_acquire);
            const auto previousScope = creatingFocusMapTask;
            if (matchedFocusEntry) {
                creatingFocusMapTask = true;
                focusMapPublishCalls.fetch_add(1, std::memory_order_relaxed);
            }
            originalFocusShadowMapPublish(shadowEntry);
            creatingFocusMapTask = previousScope;
        }

        void registerPendingFocusTask(
            const std::uintptr_t task,
            const std::uintptr_t descriptor,
            const FocusShadowTaskKind kind) noexcept
        {
            if (!task || kind == FocusShadowTaskKind::unknown ||
                (!descriptor &&
                    kind != FocusShadowTaskKind::shadowMapMode1E)) {
                return;
            }
            constexpr std::uintptr_t kReservedTask = UINTPTR_MAX;
            for (auto& pending : pendingFocusTasks) {
                std::uintptr_t empty{};
                if (!pending.task.compare_exchange_strong(
                        empty,
                        kReservedTask,
                        std::memory_order_acq_rel,
                        std::memory_order_relaxed)) {
                    continue;
                }
                pending.descriptor = descriptor;
                pending.producer = currentFocusShadowProducerId.load(
                    std::memory_order_acquire);
                pending.kind = kind;
                pending.task.store(task, std::memory_order_release);
                focusTasksRegistered.fetch_add(1, std::memory_order_relaxed);
                return;
            }
            droppedFocusTasks.fetch_add(1, std::memory_order_relaxed);
        }

        [[nodiscard]] bool takePendingFocusTask(
            const std::uintptr_t task,
            const bool mapTask,
            ActiveFocusTask& output) noexcept
        {
            if (!task) {
                return false;
            }
            constexpr std::uintptr_t kClaimedTask = UINTPTR_MAX - 1;
            for (auto& pending : pendingFocusTasks) {
                if (pending.task.load(std::memory_order_acquire) != task ||
                    (pending.kind ==
                        FocusShadowTaskKind::shadowMapMode1E) != mapTask) {
                    continue;
                }
                auto expected = task;
                if (!pending.task.compare_exchange_strong(
                        expected,
                        kClaimedTask,
                        std::memory_order_acq_rel,
                        std::memory_order_relaxed)) {
                    continue;
                }
                output.active = true;
                output.kind = pending.kind;
                output.task = task;
                output.descriptor = pending.descriptor;
                output.producer = pending.producer;
                output.currentTargetPath = SIZE_MAX;
                if (output.kind == FocusShadowTaskKind::shadowMapMode1E) {
                    output.descriptorFlags = 0x1E;
                } else {
                    std::memcpy(
                        &output.descriptorFlags,
                        reinterpret_cast<const void*>(
                            output.descriptor + kRenderPassFlagsOffset),
                        sizeof(output.descriptorFlags));
                }
                pending.descriptor = 0;
                pending.producer = 0;
                pending.kind = FocusShadowTaskKind::unknown;
                pending.task.store(0, std::memory_order_release);
                return true;
            }
            return false;
        }

        void __fastcall hookFocusShadowQueue(
            const std::uintptr_t owner,
            const std::uintptr_t descriptor,
            std::uintptr_t* batchState,
            const std::uint8_t mode) noexcept
        {
            if (!originalFocusShadowQueue) {
                return;
            }
            observeShadowQueue();
            FocusShadowTaskKind kind{ FocusShadowTaskKind::unknown };
            const auto returnAddress = reinterpret_cast<std::uintptr_t>(
                _ReturnAddress());
            const auto phase = capturePhase.load(std::memory_order_acquire);
            if (phase != CapturePhase::complete &&
                phase != CapturePhase::failed) {
                if (focusShadowModuleBase &&
                    returnAddress == focusShadowModuleBase +
                            kFocusShadowSetQueueReturnRva) {
                    kind = FocusShadowTaskKind::descriptorBitSet;
                } else if (focusShadowModuleBase &&
                           returnAddress == focusShadowModuleBase +
                                   kFocusShadowClearQueueReturnRva) {
                    kind = FocusShadowTaskKind::descriptorBitClear;
                }
            }

            const auto previousKind = creatingFocusTask;
            if (kind != FocusShadowTaskKind::unknown) {
                creatingFocusTask = kind;
                focusQueueCalls.fetch_add(1, std::memory_order_relaxed);
            }
            originalFocusShadowQueue(
                owner,
                descriptor,
                batchState,
                mode);
            creatingFocusTask = previousKind;
        }

        void __fastcall hookFocusShadowTaskPrepare(
            const std::uintptr_t task) noexcept
        {
            if (!originalFocusShadowTaskPrepare) {
                return;
            }
            if (creatingFocusMapTask && task) {
                registerPendingFocusTask(
                    task,
                    0,
                    FocusShadowTaskKind::shadowMapMode1E);
            } else if (creatingFocusTask != FocusShadowTaskKind::unknown &&
                task) {
                std::uintptr_t descriptor{};
                std::memcpy(
                    &descriptor,
                    reinterpret_cast<const void*>(
                        task + kRenderBatchDescriptorOffset),
                    sizeof(descriptor));
                registerPendingFocusTask(
                    task,
                    descriptor,
                    creatingFocusTask);
            }
            originalFocusShadowTaskPrepare(task);
        }

        void __fastcall hookFocusShadowTaskExecute(
            const std::uintptr_t callable) noexcept
        {
            if (!originalFocusShadowTaskExecute) {
                return;
            }
            beginShadowTaskExecution();
            std::uintptr_t task{};
            if (callable) {
                std::memcpy(
                    &task,
                    reinterpret_cast<const void*>(callable + 0x8),
                    sizeof(task));
            }
            ActiveFocusTask candidate;
            if (!takePendingFocusTask(task, false, candidate)) {
                originalFocusShadowTaskExecute(callable);
                endShadowTaskExecution();
                return;
            }

            const auto previousTask = activeFocusTask;
            activeFocusTask = candidate;
            focusTasksExecuted.fetch_add(1, std::memory_order_relaxed);
            originalFocusShadowTaskExecute(callable);
            activeFocusTask = previousTask;
            endShadowTaskExecution();
        }

        void __fastcall hookFocusShadowMapTaskExecute(
            const std::uintptr_t callable) noexcept
        {
            if (!originalFocusShadowMapTaskExecute) {
                return;
            }
            std::uintptr_t taskOwner{};
            std::uint8_t mode{};
            if (callable) {
                std::memcpy(
                    &taskOwner,
                    reinterpret_cast<const void*>(callable + 0x8),
                    sizeof(taskOwner));
                std::memcpy(
                    &mode,
                    reinterpret_cast<const void*>(callable + 0x10),
                    sizeof(mode));
            }
            if (!taskOwner || mode != 0x1E) {
                originalFocusShadowMapTaskExecute(callable);
                return;
            }
            beginShadowTaskExecution();
            ActiveFocusTask candidate;
            if (!takePendingFocusTask(taskOwner, true, candidate)) {
                originalFocusShadowMapTaskExecute(callable);
                endShadowTaskExecution();
                return;
            }
            const auto previousTask = activeFocusTask;
            activeFocusTask = candidate;
            shadowMapTasksExecuted.fetch_add(1, std::memory_order_relaxed);
            originalFocusShadowMapTaskExecute(callable);
            activeFocusTask = previousTask;
            endShadowTaskExecution();
        }

        [[nodiscard]] std::uint32_t identifyShadowMap(
            ID3D11ShaderResourceView* view) noexcept
        {
            if (!view) {
                return 0;
            }
            for (std::size_t index = 0; index < trackedShadowMapCount;
                 ++index) {
                if (trackedShadowMaps[index].Get() == view) {
                    return static_cast<std::uint32_t>(index + 1);
                }
            }
            if (trackedShadowMapCount >= trackedShadowMaps.size()) {
                return 0xFFFFFFFFu;
            }
            trackedShadowMaps[trackedShadowMapCount] = view;
            ++trackedShadowMapCount;
            return static_cast<std::uint32_t>(trackedShadowMapCount);
        }

        [[nodiscard]] std::uint32_t identifyShadowTexture(
            ID3D11Resource* resource) noexcept
        {
            if (!resource) {
                return 0;
            }
            if (shadowTextureWriter.test_and_set(
                    std::memory_order_acquire)) {
                return 0xFFFFFFFFu;
            }
            std::uint32_t ordinal{};
            for (std::size_t index = 0;
                 index < trackedShadowTextureCount;
                 ++index) {
                if (trackedShadowTextures[index].Get() == resource) {
                    ordinal = static_cast<std::uint32_t>(index + 1);
                    break;
                }
            }
            if (ordinal == 0) {
                if (trackedShadowTextureCount <
                    trackedShadowTextures.size()) {
                    trackedShadowTextures[trackedShadowTextureCount] =
                        resource;
                    ++trackedShadowTextureCount;
                    ordinal = static_cast<std::uint32_t>(
                        trackedShadowTextureCount);
                } else {
                    ordinal = 0xFFFFFFFFu;
                }
            }
            shadowTextureWriter.clear(std::memory_order_release);
            return ordinal;
        }

        void describeTaskTexture(
            ID3D11Resource* resource,
            FocusShadowTaskView& output) noexcept
        {
            if (!resource) {
                return;
            }
            output.resourceOrdinal = identifyShadowTexture(resource);
            Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
            if (FAILED(resource->QueryInterface(
                    IID_PPV_ARGS(texture.ReleaseAndGetAddressOf())))) {
                return;
            }
            D3D11_TEXTURE2D_DESC description{};
            texture->GetDesc(&description);
            output.resourceFormat = static_cast<std::uint32_t>(
                description.Format);
            output.width = description.Width;
            output.height = description.Height;
            output.resourceArraySize = description.ArraySize;
            output.sampleCount = description.SampleDesc.Count;
        }

        [[nodiscard]] FocusShadowTaskView describeTaskDepthTarget(
            ID3D11DepthStencilView* view) noexcept
        {
            FocusShadowTaskView output;
            if (!view) {
                return output;
            }
            output.present = true;
            D3D11_DEPTH_STENCIL_VIEW_DESC description{};
            view->GetDesc(&description);
            output.viewFormat = static_cast<std::uint32_t>(
                description.Format);
            output.viewDimension = static_cast<std::uint32_t>(
                description.ViewDimension);
            switch (description.ViewDimension) {
            case D3D11_DSV_DIMENSION_TEXTURE2D:
                output.mipSlice = description.Texture2D.MipSlice;
                output.viewArraySize = 1;
                break;
            case D3D11_DSV_DIMENSION_TEXTURE2DARRAY:
                output.mipSlice = description.Texture2DArray.MipSlice;
                output.firstArraySlice =
                    description.Texture2DArray.FirstArraySlice;
                output.viewArraySize = description.Texture2DArray.ArraySize;
                break;
            case D3D11_DSV_DIMENSION_TEXTURE2DMS:
                output.viewArraySize = 1;
                break;
            case D3D11_DSV_DIMENSION_TEXTURE2DMSARRAY:
                output.firstArraySlice =
                    description.Texture2DMSArray.FirstArraySlice;
                output.viewArraySize =
                    description.Texture2DMSArray.ArraySize;
                break;
            default:
                break;
            }
            ID3D11Resource* acquired{};
            view->GetResource(&acquired);
            Microsoft::WRL::ComPtr<ID3D11Resource> resource;
            resource.Attach(acquired);
            describeTaskTexture(resource.Get(), output);
            return output;
        }

        [[nodiscard]] FocusShadowTaskView describeTaskRenderTarget(
            ID3D11RenderTargetView* view) noexcept
        {
            FocusShadowTaskView output;
            if (!view) {
                return output;
            }
            output.present = true;
            D3D11_RENDER_TARGET_VIEW_DESC description{};
            view->GetDesc(&description);
            output.viewFormat = static_cast<std::uint32_t>(
                description.Format);
            output.viewDimension = static_cast<std::uint32_t>(
                description.ViewDimension);
            switch (description.ViewDimension) {
            case D3D11_RTV_DIMENSION_TEXTURE2D:
                output.mipSlice = description.Texture2D.MipSlice;
                output.viewArraySize = 1;
                break;
            case D3D11_RTV_DIMENSION_TEXTURE2DARRAY:
                output.mipSlice = description.Texture2DArray.MipSlice;
                output.firstArraySlice =
                    description.Texture2DArray.FirstArraySlice;
                output.viewArraySize = description.Texture2DArray.ArraySize;
                break;
            case D3D11_RTV_DIMENSION_TEXTURE2DMS:
                output.viewArraySize = 1;
                break;
            case D3D11_RTV_DIMENSION_TEXTURE2DMSARRAY:
                output.firstArraySlice =
                    description.Texture2DMSArray.FirstArraySlice;
                output.viewArraySize =
                    description.Texture2DMSArray.ArraySize;
                break;
            default:
                break;
            }
            ID3D11Resource* acquired{};
            view->GetResource(&acquired);
            Microsoft::WRL::ComPtr<ID3D11Resource> resource;
            resource.Attach(acquired);
            describeTaskTexture(resource.Get(), output);
            return output;
        }

        [[nodiscard]] bool sameTaskView(
            const FocusShadowTaskView& left,
            const FocusShadowTaskView& right) noexcept
        {
            return left.present == right.present &&
                left.resourceOrdinal == right.resourceOrdinal &&
                left.viewFormat == right.viewFormat &&
                left.viewDimension == right.viewDimension &&
                left.mipSlice == right.mipSlice &&
                left.firstArraySlice == right.firstArraySlice &&
                left.viewArraySize == right.viewArraySize &&
                left.resourceFormat == right.resourceFormat &&
                left.width == right.width &&
                left.height == right.height &&
                left.resourceArraySize == right.resourceArraySize &&
                left.sampleCount == right.sampleCount;
        }

        [[nodiscard]] bool sameTaskTargetPath(
            const FocusShadowTaskTargetPath& left,
            const FocusShadowTaskTargetPath& right) noexcept
        {
            if (left.kind != right.kind ||
                left.descriptorFlags != right.descriptorFlags ||
                left.renderTargetViewCount != right.renderTargetViewCount ||
                !sameTaskView(left.depthTarget, right.depthTarget)) {
                return false;
            }
            for (std::size_t index = 0;
                 index < left.renderTargets.size();
                 ++index) {
                if (!sameTaskView(
                        left.renderTargets[index],
                        right.renderTargets[index])) {
                    return false;
                }
            }
            return true;
        }

        void recordFocusTaskTargets(
            const std::uint32_t renderTargetViewCount,
            ID3D11RenderTargetView* const* renderTargets,
            ID3D11DepthStencilView* depthTarget) noexcept
        {
            if (!activeFocusTask.active) {
                return;
            }
            activeFocusTask.currentTargetPath = SIZE_MAX;
            FocusShadowTaskTargetPath candidate;
            candidate.kind = activeFocusTask.kind;
            candidate.descriptorFlags = activeFocusTask.descriptorFlags;
            candidate.threadId = GetCurrentThreadId();
            candidate.renderTargetViewCount = renderTargetViewCount;
            candidate.occurrences = 1;
            candidate.firstProducer = activeFocusTask.producer;
            candidate.lastProducer = activeFocusTask.producer;
            candidate.firstTaskOwner = activeFocusTask.task;
            candidate.lastTaskOwner = activeFocusTask.task;
            candidate.depthTarget = describeTaskDepthTarget(depthTarget);
            if (candidate.kind == FocusShadowTaskKind::shadowMapMode1E &&
                (!candidate.depthTarget.present ||
                    candidate.depthTarget.viewDimension !=
                        D3D11_DSV_DIMENSION_TEXTURE2DARRAY ||
                    candidate.depthTarget.resourceFormat !=
                        DXGI_FORMAT_R16_TYPELESS ||
                    candidate.depthTarget.width != 8192 ||
                    candidate.depthTarget.height != 8192 ||
                    candidate.depthTarget.resourceArraySize != 4)) {
                return;
            }
            const auto retainedCount = (std::min)(
                static_cast<std::size_t>(renderTargetViewCount),
                candidate.renderTargets.size());
            for (std::size_t index = 0; index < retainedCount; ++index) {
                candidate.renderTargets[index] = describeTaskRenderTarget(
                    renderTargets ? renderTargets[index] : nullptr);
            }

            if (taskTargetPathWriter.test_and_set(
                    std::memory_order_acquire)) {
                activeFocusTask.currentTargetPath = SIZE_MAX;
                droppedTaskTargetPaths.fetch_add(
                    1,
                    std::memory_order_relaxed);
                return;
            }
            for (std::size_t index = 0;
                 index < taskTargetPathCount;
                 ++index) {
                auto& path = taskTargetPaths[index];
                if (!sameTaskTargetPath(path, candidate)) {
                    continue;
                }
                ++path.occurrences;
                path.lastProducer = candidate.lastProducer;
                path.lastTaskOwner = candidate.lastTaskOwner;
                activeFocusTask.currentTargetPath = index;
                taskTargetPathWriter.clear(std::memory_order_release);
                return;
            }
            if (taskTargetPathCount < taskTargetPaths.size()) {
                activeFocusTask.currentTargetPath = taskTargetPathCount;
                taskTargetPaths[taskTargetPathCount++] = candidate;
            } else {
                activeFocusTask.currentTargetPath = SIZE_MAX;
                droppedTaskTargetPaths.fetch_add(
                    1,
                    std::memory_order_relaxed);
            }
            taskTargetPathWriter.clear(std::memory_order_release);
        }

        void recordFocusTaskDraw() noexcept
        {
            if (!activeFocusTask.active) {
                return;
            }
            const auto pathIndex = activeFocusTask.currentTargetPath;
            if (pathIndex == SIZE_MAX) {
                focusTaskDrawsWithoutTarget.fetch_add(
                    1,
                    std::memory_order_relaxed);
                return;
            }
            if (taskTargetPathWriter.test_and_set(
                    std::memory_order_acquire)) {
                droppedTaskTargetPaths.fetch_add(
                    1,
                    std::memory_order_relaxed);
                return;
            }
            if (pathIndex < taskTargetPathCount) {
                ++taskTargetPaths[pathIndex].drawCalls;
            } else {
                focusTaskDrawsWithoutTarget.fetch_add(
                    1,
                    std::memory_order_relaxed);
            }
            taskTargetPathWriter.clear(std::memory_order_release);
        }

        [[nodiscard]] FocusShadowResourceBinding describeShadowMap(
            ID3D11ShaderResourceView* view) noexcept
        {
            FocusShadowResourceBinding output;
            if (!view) {
                return output;
            }
            output.present = true;
            output.ordinal = identifyShadowMap(view);

            D3D11_SHADER_RESOURCE_VIEW_DESC viewDescription{};
            view->GetDesc(&viewDescription);
            output.viewFormat = static_cast<std::uint32_t>(
                viewDescription.Format);
            output.viewDimension = static_cast<std::uint32_t>(
                viewDescription.ViewDimension);
            if (viewDescription.ViewDimension ==
                D3D11_SRV_DIMENSION_TEXTURE2DARRAY) {
                output.mostDetailedMip =
                    viewDescription.Texture2DArray.MostDetailedMip;
                output.mipLevels = viewDescription.Texture2DArray.MipLevels;
                output.firstArraySlice =
                    viewDescription.Texture2DArray.FirstArraySlice;
                output.viewArraySize =
                    viewDescription.Texture2DArray.ArraySize;
            } else if (viewDescription.ViewDimension ==
                D3D11_SRV_DIMENSION_TEXTURE2D) {
                output.mostDetailedMip =
                    viewDescription.Texture2D.MostDetailedMip;
                output.mipLevels = viewDescription.Texture2D.MipLevels;
                output.viewArraySize = 1;
            }

            ID3D11Resource* acquiredResource{};
            view->GetResource(&acquiredResource);
            Microsoft::WRL::ComPtr<ID3D11Resource> resource;
            resource.Attach(acquiredResource);
            if (!resource) {
                return output;
            }
            output.resourceOrdinal = identifyShadowTexture(resource.Get());
            D3D11_RESOURCE_DIMENSION dimension{};
            resource->GetType(&dimension);
            if (dimension != D3D11_RESOURCE_DIMENSION_TEXTURE2D) {
                return output;
            }
            Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
            if (FAILED(resource.As(&texture))) {
                return output;
            }
            D3D11_TEXTURE2D_DESC resourceDescription{};
            texture->GetDesc(&resourceDescription);
            output.resourceFormat = static_cast<std::uint32_t>(
                resourceDescription.Format);
            output.width = resourceDescription.Width;
            output.height = resourceDescription.Height;
            output.resourceArraySize = resourceDescription.ArraySize;
            return output;
        }

        struct FocusShadowDepthTargetSnapshot
        {
            FocusShadowDepthTarget recent{};
            FocusShadowDepthTarget matching{};
            std::array<FocusShadowDepthSlice,
                kFocusShadowArraySliceCount>
                matchingSlices{};
        };

        [[nodiscard]] FocusShadowDepthTargetSnapshot
            focusShadowDepthTargetSnapshot(
                const std::uint32_t resourceOrdinal) noexcept
        {
            FocusShadowDepthTargetSnapshot output;
            if (depthTargetWriter.test_and_set(
                    std::memory_order_acquire)) {
                return output;
            }
            output.recent = latestDepthTarget;
            if (resourceOrdinal != 0 &&
                resourceOrdinal <= latestDepthTargetsByResource.size()) {
                output.matching = latestDepthTargetsByResource[
                    resourceOrdinal - 1];
                output.matchingSlices = latestDepthSlicesByResource[
                    resourceOrdinal - 1];
            }
            depthTargetWriter.clear(std::memory_order_release);
            return output;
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
            if (!resources.producer.available ||
                !resources.producer.valid ||
                !resources.sceneDepth.present ||
                resources.sceneDepth.resourceOrdinal == 0 ||
                resources.sceneDepth.resourceOrdinal == 0xFFFFFFFFu ||
                resources.sceneDepth.viewDimension !=
                    D3D11_SRV_DIMENSION_TEXTURE2D ||
                resources.sceneDepth.resourceFormat !=
                    DXGI_FORMAT_R24G8_TYPELESS ||
                !resources.shadowMap.present ||
                resources.shadowMap.ordinal == 0 ||
                resources.shadowMap.ordinal == 0xFFFFFFFFu ||
                resources.shadowMap.resourceOrdinal == 0 ||
                resources.shadowMap.resourceOrdinal == 0xFFFFFFFFu ||
                resources.shadowMap.viewDimension !=
                    D3D11_SRV_DIMENSION_TEXTURE2DARRAY ||
                resources.shadowMap.viewArraySize == 0) {
                return false;
            }
            const auto layer = resources.dflightValues[11][1];
            const auto roundedLayer = std::round(layer);
            if (!std::isfinite(layer) || roundedLayer != layer ||
                layer < 0.0f ||
                layer >= resources.shadowMap.viewArraySize) {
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
                    { 0, 1, 2, 32, 33, 34, 35, 36, 37, 38, 39,
                        59, 60 })) {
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

        void failCapture(const HRESULT result) noexcept
        {
            captureResult.store(
                static_cast<std::uint32_t>(result),
                std::memory_order_relaxed);
            capturePhase.store(CapturePhase::failed, std::memory_order_release);
        }

        void issueCapture(
            ID3D11DeviceContext* context,
            const FocusShadowDrawCall& draw,
            const FocusShadowVertexShaderBinding& vertexShader) noexcept
        {
            if (context->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE) {
                return;
            }

            ID3D11Buffer* acquiredDFLight{};
            ID3D11Buffer* acquiredStereo{};
            ID3D11Buffer* acquiredCamera{};
            std::array<ID3D11ShaderResourceView*, 3> acquiredResources{};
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
            context->PSGetShaderResources(
                kSceneDepthResourceSlot,
                static_cast<UINT>(acquiredResources.size()),
                acquiredResources.data());
            Microsoft::WRL::ComPtr<ID3D11Buffer> nativeDFLight;
            Microsoft::WRL::ComPtr<ID3D11Buffer> nativeStereo;
            Microsoft::WRL::ComPtr<ID3D11Buffer> nativeCamera;
            Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>
                nativeSceneDepth;
            Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>
                nativeAlternateShadowMap;
            Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> nativeShadowMap;
            nativeDFLight.Attach(acquiredDFLight);
            nativeStereo.Attach(acquiredStereo);
            nativeCamera.Attach(acquiredCamera);
            nativeSceneDepth.Attach(acquiredResources[0]);
            nativeAlternateShadowMap.Attach(acquiredResources[1]);
            nativeShadowMap.Attach(acquiredResources[2]);

            captureResources.executionOrdinal =
                captureAttempts.load(std::memory_order_relaxed);
            captureResources.draw = draw;
            captureResources.vertexShader = vertexShader;
            captureResources.sceneDepth = describeShadowMap(
                nativeSceneDepth.Get());
            captureResources.shadowMap = describeShadowMap(
                nativeShadowMap.Get());
            captureResources.alternateShadowMap = describeShadowMap(
                nativeAlternateShadowMap.Get());
            const auto depthTargets = focusShadowDepthTargetSnapshot(
                captureResources.shadowMap.resourceOrdinal);
            const auto sceneDepthTargets = focusShadowDepthTargetSnapshot(
                captureResources.sceneDepth.resourceOrdinal);
            captureResources.recentDepthTarget = depthTargets.recent;
            captureResources.sceneDepthTarget = sceneDepthTargets.matching;
            captureResources.shadowMapDepthTarget = depthTargets.matching;
            captureResources.shadowMapDepthSlices =
                depthTargets.matchingSlices;
            captureResources.producer = focusShadowProducerSnapshot();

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

            const auto frameIndex =
                capturedFrameCount.load(std::memory_order_relaxed);
            if (frameIndex >= capturedFrames.size()) {
                failCapture(E_BOUNDS);
                return;
            }
            auto& frame = capturedFrames[frameIndex];
            frame.executionOrdinal = captureResources.executionOrdinal;
            frame.draw = captureResources.draw;
            frame.vertexShader = captureResources.vertexShader;
            frame.sceneDepth = captureResources.sceneDepth;
            frame.shadowMap = captureResources.shadowMap;
            frame.alternateShadowMap =
                captureResources.alternateShadowMap;
            frame.recentDepthTarget = captureResources.recentDepthTarget;
            frame.sceneDepthTarget = captureResources.sceneDepthTarget;
            frame.shadowMapDepthTarget =
                captureResources.shadowMapDepthTarget;
            frame.shadowMapDepthSlices =
                captureResources.shadowMapDepthSlices;
            frame.producer = captureResources.producer;
            frame.dflight = captureResources.dflightValues;
            frame.stereo = captureResources.stereoValues;
            frame.camera = captureResources.cameraValues;
            frame.valid = validCapture(captureResources);
            captureValid.store(
                captureValid.load(std::memory_order_relaxed) && frame.valid,
                std::memory_order_relaxed);
            const auto frameCount = frameIndex + 1;
            capturedFrameCount.store(frameCount, std::memory_order_relaxed);
            captureResult.store(
                static_cast<std::uint32_t>(S_OK),
                std::memory_order_relaxed);
            captureResources = {};
            if (frameCount == capturedFrames.size()) {
                capturePhase.store(
                    CapturePhase::complete,
                    std::memory_order_release);
            } else {
                cooldownExecutions = kExecutionsBetweenFrames;
                capturePhase.store(
                    CapturePhase::cooldown,
                    std::memory_order_release);
            }
        }
    }

    void observeFocusShadowRenderTargets(
        const std::uint32_t renderTargetViewCount,
        ID3D11RenderTargetView* const* renderTargets,
        ID3D11DepthStencilView* depthTarget) noexcept
    {
        if (activeFocusTask.active &&
            activeFocusTask.kind == FocusShadowTaskKind::shadowMapMode1E) {
            fixes::observeExactFocusShadowMapTarget(depthTarget);
        }
        const auto phase = capturePhase.load(std::memory_order_acquire);
        if (phase == CapturePhase::complete ||
            phase == CapturePhase::failed) {
            return;
        }
        recordFocusTaskTargets(
            renderTargetViewCount,
            renderTargets,
            depthTarget);
        currentDepthTargetResource.store(0, std::memory_order_release);
        currentDepthTargetFirstSlice.store(0, std::memory_order_release);
        currentDepthTargetArraySize.store(0, std::memory_order_release);
        if (!depthTarget) {
            return;
        }
        D3D11_DEPTH_STENCIL_VIEW_DESC viewDescription{};
        depthTarget->GetDesc(&viewDescription);
        ID3D11Resource* acquiredResource{};
        depthTarget->GetResource(&acquiredResource);
        Microsoft::WRL::ComPtr<ID3D11Resource> resource;
        resource.Attach(acquiredResource);
        if (!resource) {
            return;
        }
        Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
        if (FAILED(resource.As(&texture))) {
            return;
        }
        D3D11_TEXTURE2D_DESC resourceDescription{};
        texture->GetDesc(&resourceDescription);
        const auto shadowArray =
            viewDescription.ViewDimension ==
                D3D11_DSV_DIMENSION_TEXTURE2DARRAY &&
            resourceDescription.Width == 8192 &&
            resourceDescription.Height == 8192 &&
            resourceDescription.ArraySize == 4 &&
            resourceDescription.Format == DXGI_FORMAT_R16_TYPELESS;
        const auto stereoSceneDepth =
            viewDescription.ViewDimension == D3D11_DSV_DIMENSION_TEXTURE2D &&
            resourceDescription.Width >= 1024 &&
            resourceDescription.Height >= 720 &&
            resourceDescription.ArraySize == 1 &&
            resourceDescription.Format == DXGI_FORMAT_R24G8_TYPELESS;
        if (!shadowArray && !stereoSceneDepth) {
            return;
        }

        FocusShadowDepthTarget candidate;
        candidate.present = true;
        candidate.resourceOrdinal = identifyShadowTexture(resource.Get());
        if (candidate.resourceOrdinal == 0 ||
            candidate.resourceOrdinal == 0xFFFFFFFFu ||
            candidate.resourceOrdinal >
                latestDepthTargetsByResource.size()) {
            return;
        }
        candidate.sequence = depthTargetSequence.fetch_add(
            1,
            std::memory_order_relaxed) + 1;
        candidate.viewFormat = static_cast<std::uint32_t>(
            viewDescription.Format);
        candidate.viewDimension = static_cast<std::uint32_t>(
            viewDescription.ViewDimension);
        if (viewDescription.ViewDimension ==
            D3D11_DSV_DIMENSION_TEXTURE2DARRAY) {
            candidate.mipSlice = viewDescription.Texture2DArray.MipSlice;
            candidate.firstArraySlice =
                viewDescription.Texture2DArray.FirstArraySlice;
            candidate.viewArraySize =
                viewDescription.Texture2DArray.ArraySize;
        } else {
            candidate.mipSlice = viewDescription.Texture2D.MipSlice;
            candidate.firstArraySlice = 0;
            candidate.viewArraySize = 1;
        }
        candidate.resourceFormat = static_cast<std::uint32_t>(
            resourceDescription.Format);
        candidate.width = resourceDescription.Width;
        candidate.height = resourceDescription.Height;
        candidate.resourceArraySize = resourceDescription.ArraySize;

        if (depthTargetWriter.test_and_set(std::memory_order_acquire)) {
            return;
        }
        const auto resourceIndex = candidate.resourceOrdinal - 1;
        const auto& previous =
            latestDepthTargetsByResource[resourceIndex];
        candidate.bindCount = previous.bindCount + 1;
        candidate.drawCount = previous.drawCount;
        candidate.lastDrawSequence = previous.lastDrawSequence;
        latestDepthTarget = candidate;
        latestDepthTargetsByResource[resourceIndex] = candidate;
        auto& slices = latestDepthSlicesByResource[resourceIndex];
        const auto sliceEnd = (std::min)(
            candidate.firstArraySlice + candidate.viewArraySize,
            static_cast<std::uint32_t>(slices.size()));
        const auto producerId = currentFocusShadowProducerId.load(
            std::memory_order_acquire);
        for (auto slice = candidate.firstArraySlice;
             slice < sliceEnd;
             ++slice) {
            auto& state = slices[slice];
            state.present = true;
            ++state.bindCount;
            state.lastBindSequence = candidate.sequence;
            state.producerAtLastBind = producerId;
        }
        depthTargetWriter.clear(std::memory_order_release);
        currentDepthTargetFirstSlice.store(
            candidate.firstArraySlice,
            std::memory_order_release);
        currentDepthTargetArraySize.store(
            candidate.viewArraySize,
            std::memory_order_release);
        currentDepthTargetResource.store(
            candidate.resourceOrdinal,
            std::memory_order_release);
    }

    void observeFocusShadowDepthDraw() noexcept
    {
        const auto phase = capturePhase.load(std::memory_order_acquire);
        if (phase == CapturePhase::complete ||
            phase == CapturePhase::failed) {
            return;
        }
        recordFocusTaskDraw();
        const auto resourceOrdinal = currentDepthTargetResource.load(
            std::memory_order_acquire);
        const auto firstSlice = currentDepthTargetFirstSlice.load(
            std::memory_order_acquire);
        const auto arraySize = currentDepthTargetArraySize.load(
            std::memory_order_acquire);
        if (resourceOrdinal == 0 ||
            resourceOrdinal > latestDepthTargetsByResource.size() ||
            arraySize == 0) {
            return;
        }
        const auto drawSequence = depthDrawSequence.fetch_add(
            1,
            std::memory_order_relaxed) + 1;
        if (depthTargetWriter.test_and_set(std::memory_order_acquire)) {
            return;
        }
        auto& resourceTarget = latestDepthTargetsByResource[
            resourceOrdinal - 1];
        if (resourceTarget.present &&
            resourceTarget.resourceOrdinal == resourceOrdinal) {
            ++resourceTarget.drawCount;
            resourceTarget.lastDrawSequence = drawSequence;
            if (latestDepthTarget.resourceOrdinal == resourceOrdinal) {
                latestDepthTarget.drawCount = resourceTarget.drawCount;
                latestDepthTarget.lastDrawSequence = drawSequence;
            }
            auto& slices = latestDepthSlicesByResource[
                resourceOrdinal - 1];
            const auto sliceEnd = (std::min)(
                firstSlice + arraySize,
                static_cast<std::uint32_t>(slices.size()));
            const auto producerId = currentFocusShadowProducerId.load(
                std::memory_order_acquire);
            for (auto slice = firstSlice; slice < sliceEnd; ++slice) {
                auto& state = slices[slice];
                state.present = true;
                ++state.drawCount;
                state.lastDrawSequence = drawSequence;
                state.producerAtLastDraw = producerId;
            }
        }
        depthTargetWriter.clear(std::memory_order_release);
    }

    bool focusShadowCaptureNeedsDrawContract() noexcept
    {
        const auto phase = capturePhase.load(std::memory_order_acquire);
        return phase != CapturePhase::complete &&
            phase != CapturePhase::failed;
    }

    void advanceFocusShadowCapture(
        ID3D11DeviceContext* context,
        const FocusShadowDrawCall& draw,
        const FocusShadowVertexShaderBinding& vertexShader) noexcept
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
            issueCapture(context, draw, vertexShader);
        } else if (phase == CapturePhase::copyIssued) {
            pollCapture(context);
        } else if (phase == CapturePhase::cooldown) {
            if (cooldownExecutions != 0) {
                --cooldownExecutions;
            }
            if (cooldownExecutions == 0) {
                issueCapture(context, draw, vertexShader);
            }
        }
        captureWriter.clear(std::memory_order_release);
    }

    bool installFocusShadowCaptureHooks() noexcept
    {
        if (focusShadowCaptureHooksInstalled.load(
                std::memory_order_acquire)) {
            return true;
        }
        const auto module = reinterpret_cast<std::uintptr_t>(
            GetModuleHandleW(nullptr));
        if (!module || module > UINTPTR_MAX - kFocusShadowProducerRva ||
            module > UINTPTR_MAX - kFocusShadowQueueRva ||
            module > UINTPTR_MAX - kFocusShadowTaskPrepareRva ||
            module > UINTPTR_MAX - kFocusShadowTaskExecuteRva ||
            module > UINTPTR_MAX - kFocusShadowMapPublishRva ||
            module > UINTPTR_MAX - kFocusShadowMapTaskExecuteRva) {
            return false;
        }

        const std::array<void*, 6> targets{
            reinterpret_cast<void*>(module + kFocusShadowProducerRva),
            reinterpret_cast<void*>(module + kFocusShadowQueueRva),
            reinterpret_cast<void*>(module + kFocusShadowTaskPrepareRva),
            reinterpret_cast<void*>(module + kFocusShadowTaskExecuteRva),
            reinterpret_cast<void*>(module + kFocusShadowMapPublishRva),
            reinterpret_cast<void*>(module + kFocusShadowMapTaskExecuteRva),
        };
        const std::array<const char*, 6> targetNames{
            "producer",
            "queue",
            "task-prepare",
            "task-execute",
            "map-publish",
            "map-task-execute",
        };
        const std::array<std::uintptr_t, 6> targetRvas{
            kFocusShadowProducerRva,
            kFocusShadowQueueRva,
            kFocusShadowTaskPrepareRva,
            kFocusShadowTaskExecuteRva,
            kFocusShadowMapPublishRva,
            kFocusShadowMapTaskExecuteRva,
        };
        const std::array<NativeEntryIdentity, 6> identities{
            inspectNativeEntry(
                targets[0],
                kFocusShadowProducerEntry.data(),
                kFocusShadowProducerEntry.size()),
            inspectNativeEntry(
                targets[1],
                kFocusShadowQueueEntry.data(),
                kFocusShadowQueueEntry.size()),
            inspectNativeEntry(
                targets[2],
                kFocusShadowTaskPrepareEntry.data(),
                kFocusShadowTaskPrepareEntry.size()),
            inspectNativeEntry(
                targets[3],
                kFocusShadowTaskExecuteEntry.data(),
                kFocusShadowTaskExecuteEntry.size()),
            inspectNativeEntry(
                targets[4],
                kFocusShadowMapPublishEntry.data(),
                kFocusShadowMapPublishEntry.size()),
            inspectNativeEntry(
                targets[5],
                kFocusShadowMapTaskExecuteEntry.data(),
                kFocusShadowMapTaskExecuteEntry.size()),
        };
        if (std::any_of(
                identities.begin(),
                identities.end(),
                [](const NativeEntryIdentity& identity) noexcept {
                    return !identity.matches;
                })) {
            for (std::size_t index = 0; index < identities.size(); ++index) {
                const auto& identity = identities[index];
                logging::critical(
                    "Focus-shadow native entry {} RVA 0x{:X}: executable={}, matches={}, live=[{:016X} {:016X} {:016X} {:016X}].",
                    targetNames[index],
                    targetRvas[index],
                    identity.executable,
                    identity.matches,
                    identity.liveWords[0],
                    identity.liveWords[1],
                    identity.liveWords[2],
                    identity.liveWords[3]);
            }
            return false;
        }

        const std::array<void*, 6> detours{
            reinterpret_cast<void*>(&hookFocusShadowProducer),
            reinterpret_cast<void*>(&hookFocusShadowQueue),
            reinterpret_cast<void*>(&hookFocusShadowTaskPrepare),
            reinterpret_cast<void*>(&hookFocusShadowTaskExecute),
            reinterpret_cast<void*>(&hookFocusShadowMapPublish),
            reinterpret_cast<void*>(&hookFocusShadowMapTaskExecute),
        };
        std::array<void*, 6> trampolines{};
        std::size_t createdCount{};
        for (; createdCount < targets.size(); ++createdCount) {
            const auto status = MH_CreateHook(
                targets[createdCount],
                detours[createdCount],
                &trampolines[createdCount]);
            if (status != MH_OK ||
                !executableRange(trampolines[createdCount], 1)) {
                logging::critical(
                    "Focus-shadow native hook creation failed for {} RVA 0x{:X}: status={}, trampolineExecutable={}.",
                    targetNames[createdCount],
                    targetRvas[createdCount],
                    static_cast<int>(status),
                    status == MH_OK &&
                        executableRange(trampolines[createdCount], 1));
                if (status == MH_OK) {
                    ++createdCount;
                }
                break;
            }
        }
        if (createdCount != targets.size()) {
            for (std::size_t index = 0; index < createdCount; ++index) {
                (void)MH_RemoveHook(targets[index]);
            }
            return false;
        }

        originalFocusShadowProducer =
            reinterpret_cast<FocusShadowProducerFunction>(trampolines[0]);
        originalFocusShadowQueue =
            reinterpret_cast<FocusShadowQueueFunction>(trampolines[1]);
        originalFocusShadowTaskPrepare =
            reinterpret_cast<FocusShadowTaskPrepareFunction>(trampolines[2]);
        originalFocusShadowTaskExecute =
            reinterpret_cast<FocusShadowTaskExecuteFunction>(trampolines[3]);
        originalFocusShadowMapPublish =
            reinterpret_cast<FocusShadowMapPublishFunction>(trampolines[4]);
        originalFocusShadowMapTaskExecute =
            reinterpret_cast<FocusShadowMapTaskExecuteFunction>(
                trampolines[5]);
        focusShadowModuleBase = module;
        focusShadowHookTargets = targets;

        auto queueStatus = MH_OK;
        std::size_t queueIndex{};
        for (; queueIndex < targets.size(); ++queueIndex) {
            queueStatus = MH_QueueEnableHook(targets[queueIndex]);
            if (queueStatus != MH_OK) {
                break;
            }
        }
        auto applyStatus = MH_OK;
        if (queueStatus == MH_OK) {
            applyStatus = MH_ApplyQueued();
        }
        const auto applied =
            queueStatus == MH_OK && applyStatus == MH_OK;
        const auto producerPatched =
            std::memcmp(
                targets[0],
                kFocusShadowProducerEntry.data(),
                kFocusShadowProducerEntry.size()) != 0;
        const auto queuePatched =
            std::memcmp(
                targets[1],
                kFocusShadowQueueEntry.data(),
                kFocusShadowQueueEntry.size()) != 0;
        const auto preparePatched =
            std::memcmp(
                targets[2],
                kFocusShadowTaskPrepareEntry.data(),
                kFocusShadowTaskPrepareEntry.size()) != 0;
        const auto executePatched =
            std::memcmp(
                targets[3],
                kFocusShadowTaskExecuteEntry.data(),
                kFocusShadowTaskExecuteEntry.size()) != 0;
        const auto mapExecutePatched =
            std::memcmp(
                targets[5],
                kFocusShadowMapTaskExecuteEntry.data(),
                kFocusShadowMapTaskExecuteEntry.size()) != 0;
        const auto mapPublishPatched =
            std::memcmp(
                targets[4],
                kFocusShadowMapPublishEntry.data(),
                kFocusShadowMapPublishEntry.size()) != 0;
        if (!applied || !producerPatched || !queuePatched ||
            !preparePatched || !executePatched || !mapPublishPatched ||
            !mapExecutePatched) {
            logging::critical(
                "Focus-shadow native hook activation failed: queueIndex={}, queueStatus={}, applyStatus={}, patched=[{},{},{},{},{},{}].",
                queueIndex,
                static_cast<int>(queueStatus),
                static_cast<int>(applyStatus),
                producerPatched,
                queuePatched,
                preparePatched,
                executePatched,
                mapPublishPatched,
                mapExecutePatched);
            for (const auto target : targets) {
                (void)MH_DisableHook(target);
                (void)MH_RemoveHook(target);
            }
            originalFocusShadowProducer = nullptr;
            originalFocusShadowQueue = nullptr;
            originalFocusShadowTaskPrepare = nullptr;
            originalFocusShadowTaskExecute = nullptr;
            originalFocusShadowMapPublish = nullptr;
            originalFocusShadowMapTaskExecute = nullptr;
            focusShadowHookTargets = {};
            focusShadowModuleBase = 0;
            return false;
        }
        focusShadowCaptureHooksInstalled.store(
            true,
            std::memory_order_release);
        return true;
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
        output.captureHooksInstalled =
            focusShadowCaptureHooksInstalled.load(
                std::memory_order_acquire) &&
            focusShadowHookTargets[0] != nullptr &&
            focusShadowHookTargets[1] != nullptr &&
            focusShadowHookTargets[2] != nullptr &&
            focusShadowHookTargets[3] != nullptr &&
            focusShadowHookTargets[4] != nullptr &&
            focusShadowHookTargets[5] != nullptr;
        output.attempts = captureAttempts.load(std::memory_order_relaxed);
        output.pendingMaps = pendingMaps.load(std::memory_order_relaxed);
        output.producerAttempts =
            focusShadowProducerAttempts.load(std::memory_order_relaxed);
        output.producerCaptures =
            focusShadowProducerCaptures.load(std::memory_order_relaxed);
        output.focusQueueCalls = focusQueueCalls.load(
            std::memory_order_relaxed);
        output.focusTasksRegistered = focusTasksRegistered.load(
            std::memory_order_relaxed);
        output.focusTasksExecuted = focusTasksExecuted.load(
            std::memory_order_relaxed);
        output.focusMapPublishCalls = focusMapPublishCalls.load(
            std::memory_order_relaxed);
        output.shadowMapTasksExecuted = shadowMapTasksExecuted.load(
            std::memory_order_relaxed);
        output.droppedFocusTasks = droppedFocusTasks.load(
            std::memory_order_relaxed);
        output.droppedTaskTargetPaths = droppedTaskTargetPaths.load(
            std::memory_order_relaxed);
        output.focusTaskDrawsWithoutTarget =
            focusTaskDrawsWithoutTarget.load(std::memory_order_relaxed);
        output.result = captureResult.load(std::memory_order_relaxed);
        output.frameCount =
            capturedFrameCount.load(std::memory_order_relaxed);
        if (output.complete) {
            output.frames = capturedFrames;
        }
        if (!taskTargetPathWriter.test_and_set(
                std::memory_order_acquire)) {
            output.taskTargetPathCount = taskTargetPathCount;
            output.taskTargetPaths = taskTargetPaths;
            taskTargetPathWriter.clear(std::memory_order_release);
        }
        return output;
    }
}

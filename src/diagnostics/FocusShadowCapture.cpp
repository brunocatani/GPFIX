#include "PCH.h"

#include "diagnostics/FocusShadowCapture.h"

#include <d3d11.h>
#include <dxgi.h>
#include <wrl/client.h>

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
        constexpr std::uintptr_t kFocusShadowProducerRva = 0x29126C0;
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

        using FocusShadowProducerFunction = void(__fastcall*)(
            std::uintptr_t,
            const float*,
            const float*,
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
        std::atomic_bool currentDepthTargetIsShadowArray{};
        std::atomic_uint64_t currentDepthTargetBindSequence{};
        std::atomic_uint64_t lastRecordedDrawBindSequence{};
        FocusShadowDepthTarget latestDepthTarget{};
        std::array<FocusShadowDepthTarget,
            kTrackedShadowTextureCount>
            latestDepthTargetsByResource{};
        std::array<std::array<FocusShadowDepthSlice,
                       kFocusShadowArraySliceCount>,
            kTrackedShadowTextureCount>
            latestDepthSlicesByResource{};
        FocusShadowProducerFunction originalFocusShadowProducer{};
        void* focusShadowProducerTarget{};
        std::atomic_bool focusShadowProducerInstalled{};
        std::atomic_uint64_t focusShadowProducerAttempts{};
        std::atomic_uint64_t focusShadowProducerCaptures{};
        std::atomic_uint64_t currentFocusShadowProducerId{};
        std::atomic_flag focusShadowProducerWriter = ATOMIC_FLAG_INIT;
        FocusShadowProducerSnapshot latestFocusShadowProducer{};
        std::atomic_flag submissionPathWriter = ATOMIC_FLAG_INIT;
        std::array<FocusShadowSubmissionPath,
            kFocusShadowSubmissionPathCount>
            submissionPaths{};
        std::size_t submissionPathCount{};
        std::atomic_uint64_t droppedSubmissionPaths{};
        std::atomic_uint64_t submissionQpcFrequency{};

        struct MainModuleRange
        {
            std::uintptr_t base{};
            std::size_t size{};
        };

        [[nodiscard]] MainModuleRange mainModuleRange() noexcept
        {
            const auto module = reinterpret_cast<std::uintptr_t>(
                GetModuleHandleW(nullptr));
            if (!module) {
                return {};
            }
            const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(
                module);
            if (dos->e_magic != IMAGE_DOS_SIGNATURE ||
                dos->e_lfanew <= 0 ||
                static_cast<std::uintptr_t>(dos->e_lfanew) >
                    0x100000u) {
                return {};
            }
            const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(
                module + static_cast<std::uintptr_t>(dos->e_lfanew));
            if (nt->Signature != IMAGE_NT_SIGNATURE ||
                nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC ||
                nt->OptionalHeader.SizeOfImage == 0) {
                return {};
            }
            return {
                module,
                static_cast<std::size_t>(nt->OptionalHeader.SizeOfImage),
            };
        }

        [[nodiscard]] std::uint32_t captureMainModuleStack(
            std::array<std::uintptr_t,
                kFocusShadowSubmissionStackDepth>& output) noexcept
        {
            std::array<void*, 32> rawFrames{};
            const auto captured = RtlCaptureStackBackTrace(
                0,
                static_cast<ULONG>(rawFrames.size()),
                rawFrames.data(),
                nullptr);
            const auto module = mainModuleRange();
            if (!module.base || !module.size ||
                module.base > UINTPTR_MAX - module.size) {
                return 0;
            }
            const auto moduleEnd = module.base + module.size;
            std::uint32_t outputCount{};
            for (USHORT index = 0;
                 index < captured && outputCount < output.size();
                 ++index) {
                const auto address = reinterpret_cast<std::uintptr_t>(
                    rawFrames[index]);
                if (address < module.base || address >= moduleEnd) {
                    continue;
                }
                output[outputCount++] = address - module.base;
            }
            return outputCount;
        }

        [[nodiscard]] bool sameSubmissionPath(
            const FocusShadowSubmissionPath& left,
            const FocusShadowSubmissionPath& right) noexcept
        {
            if (left.kind != right.kind ||
                left.firstArraySlice != right.firstArraySlice ||
                left.viewArraySize != right.viewArraySize ||
                left.stackDepth != right.stackDepth) {
                return false;
            }
            for (std::uint32_t index = 0; index < left.stackDepth; ++index) {
                if (left.stackRvas[index] != right.stackRvas[index]) {
                    return false;
                }
            }
            return true;
        }

        void recordSubmissionPath(
            const FocusShadowSubmissionKind kind,
            const std::uint32_t firstArraySlice,
            const std::uint32_t viewArraySize) noexcept
        {
            LARGE_INTEGER timestamp{};
            LARGE_INTEGER frequency{};
            if (!QueryPerformanceCounter(&timestamp)) {
                return;
            }
            if (submissionQpcFrequency.load(std::memory_order_relaxed) == 0 &&
                QueryPerformanceFrequency(&frequency)) {
                submissionQpcFrequency.store(
                    static_cast<std::uint64_t>(frequency.QuadPart),
                    std::memory_order_relaxed);
            }

            FocusShadowSubmissionPath candidate;
            candidate.kind = kind;
            candidate.firstArraySlice = firstArraySlice;
            candidate.viewArraySize = viewArraySize;
            candidate.threadId = GetCurrentThreadId();
            candidate.stackDepth = captureMainModuleStack(
                candidate.stackRvas);
            candidate.occurrences = 1;
            candidate.firstQpc = static_cast<std::uint64_t>(
                timestamp.QuadPart);
            candidate.lastQpc = candidate.firstQpc;
            candidate.firstProducer = currentFocusShadowProducerId.load(
                std::memory_order_acquire);
            candidate.lastProducer = candidate.firstProducer;

            if (submissionPathWriter.test_and_set(
                    std::memory_order_acquire)) {
                droppedSubmissionPaths.fetch_add(1, std::memory_order_relaxed);
                return;
            }
            for (std::size_t index = 0;
                 index < submissionPathCount;
                 ++index) {
                auto& path = submissionPaths[index];
                if (!sameSubmissionPath(path, candidate)) {
                    continue;
                }
                const auto delta = candidate.lastQpc - path.lastQpc;
                ++path.occurrences;
                path.lastQpc = candidate.lastQpc;
                path.lastProducer = candidate.lastProducer;
                path.totalDeltaQpc += delta;
                if (path.minimumDeltaQpc == 0 ||
                    delta < path.minimumDeltaQpc) {
                    path.minimumDeltaQpc = delta;
                }
                if (delta > path.maximumDeltaQpc) {
                    path.maximumDeltaQpc = delta;
                }
                submissionPathWriter.clear(std::memory_order_release);
                return;
            }
            if (submissionPathCount < submissionPaths.size()) {
                submissionPaths[submissionPathCount++] = candidate;
            } else {
                droppedSubmissionPaths.fetch_add(1, std::memory_order_relaxed);
            }
            submissionPathWriter.clear(std::memory_order_release);
        }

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
            const auto captureId = focusShadowProducerAttempts.fetch_add(
                1,
                std::memory_order_relaxed) + 1;
            if (!originalFocusShadowProducer) {
                return;
            }
            originalFocusShadowProducer(
                shadowEntry,
                lightBasis0,
                lightBasis1,
                currentCamera);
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

    void observeFocusShadowDepthTarget(
        ID3D11DepthStencilView* depthTarget) noexcept
    {
        const auto phase = capturePhase.load(std::memory_order_acquire);
        if (phase == CapturePhase::complete ||
            phase == CapturePhase::failed) {
            return;
        }
        currentDepthTargetResource.store(0, std::memory_order_release);
        currentDepthTargetFirstSlice.store(0, std::memory_order_release);
        currentDepthTargetArraySize.store(0, std::memory_order_release);
        currentDepthTargetIsShadowArray.store(
            false,
            std::memory_order_release);
        currentDepthTargetBindSequence.store(0, std::memory_order_release);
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
        if (shadowArray) {
            currentDepthTargetBindSequence.store(
                candidate.sequence,
                std::memory_order_release);
            currentDepthTargetIsShadowArray.store(
                true,
                std::memory_order_release);
            recordSubmissionPath(
                FocusShadowSubmissionKind::bind,
                candidate.firstArraySlice,
                candidate.viewArraySize);
        }
    }

    void observeFocusShadowDepthDraw() noexcept
    {
        const auto phase = capturePhase.load(std::memory_order_acquire);
        if (phase == CapturePhase::complete ||
            phase == CapturePhase::failed) {
            return;
        }
        const auto resourceOrdinal = currentDepthTargetResource.load(
            std::memory_order_acquire);
        const auto firstSlice = currentDepthTargetFirstSlice.load(
            std::memory_order_acquire);
        const auto arraySize = currentDepthTargetArraySize.load(
            std::memory_order_acquire);
        const auto shadowArray = currentDepthTargetIsShadowArray.load(
            std::memory_order_acquire);
        const auto bindSequence = currentDepthTargetBindSequence.load(
            std::memory_order_acquire);
        if (resourceOrdinal == 0 ||
            resourceOrdinal > latestDepthTargetsByResource.size() ||
            arraySize == 0) {
            return;
        }
        if (shadowArray && bindSequence != 0) {
            auto lastRecorded = lastRecordedDrawBindSequence.load(
                std::memory_order_relaxed);
            if (lastRecorded != bindSequence &&
                lastRecordedDrawBindSequence.compare_exchange_strong(
                    lastRecorded,
                    bindSequence,
                    std::memory_order_acq_rel)) {
                recordSubmissionPath(
                    FocusShadowSubmissionKind::firstDraw,
                    firstSlice,
                    arraySize);
            }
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

    bool installFocusShadowProducerCapture() noexcept
    {
        if (focusShadowProducerInstalled.load(std::memory_order_acquire)) {
            return true;
        }
        const auto module = reinterpret_cast<std::uintptr_t>(
            GetModuleHandleW(nullptr));
        if (!module || module > UINTPTR_MAX - kFocusShadowProducerRva) {
            return false;
        }
        auto* target = reinterpret_cast<void*>(
            module + kFocusShadowProducerRva);
        if (!executableRange(target, kFocusShadowProducerEntry.size()) ||
            std::memcmp(
                target,
                kFocusShadowProducerEntry.data(),
                kFocusShadowProducerEntry.size()) != 0) {
            return false;
        }

        void* trampoline{};
        const auto createStatus = MH_CreateHook(
            target,
            reinterpret_cast<void*>(&hookFocusShadowProducer),
            &trampoline);
        if (createStatus != MH_OK || !executableRange(trampoline, 1)) {
            if (createStatus == MH_OK) {
                (void)MH_RemoveHook(target);
            }
            return false;
        }
        originalFocusShadowProducer =
            reinterpret_cast<FocusShadowProducerFunction>(trampoline);
        const auto enableStatus = MH_EnableHook(target);
        if (enableStatus != MH_OK ||
            std::memcmp(
                target,
                kFocusShadowProducerEntry.data(),
                kFocusShadowProducerEntry.size()) == 0) {
            (void)MH_DisableHook(target);
            (void)MH_RemoveHook(target);
            originalFocusShadowProducer = nullptr;
            return false;
        }
        focusShadowProducerTarget = target;
        focusShadowProducerInstalled.store(true, std::memory_order_release);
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
        output.producerHookInstalled =
            focusShadowProducerInstalled.load(std::memory_order_acquire) &&
            focusShadowProducerTarget != nullptr;
        output.attempts = captureAttempts.load(std::memory_order_relaxed);
        output.pendingMaps = pendingMaps.load(std::memory_order_relaxed);
        output.producerAttempts =
            focusShadowProducerAttempts.load(std::memory_order_relaxed);
        output.producerCaptures =
            focusShadowProducerCaptures.load(std::memory_order_relaxed);
        output.submissionQpcFrequency =
            submissionQpcFrequency.load(std::memory_order_relaxed);
        output.droppedSubmissionPaths =
            droppedSubmissionPaths.load(std::memory_order_relaxed);
        output.result = captureResult.load(std::memory_order_relaxed);
        output.frameCount =
            capturedFrameCount.load(std::memory_order_relaxed);
        if (output.complete) {
            output.frames = capturedFrames;
        }
        if (!submissionPathWriter.test_and_set(
                std::memory_order_acquire)) {
            output.submissionPathCount = submissionPathCount;
            output.submissionPaths = submissionPaths;
            submissionPathWriter.clear(std::memory_order_release);
        }
        return output;
    }
}

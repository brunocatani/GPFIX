#include "PCH.h"

#include "diagnostics/ShadowPhase0Profiler.h"
#include "support/Logger.h"

#include <intrin.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cstring>

namespace gpfix::diagnostics
{
    namespace
    {
        constexpr std::uintptr_t kFrameCoordinatorRva = 0x2846D60;
        constexpr std::uintptr_t kCasterCollectorRva = 0x281C730;
        constexpr std::uintptr_t kPassAppendRva = 0x28206D0;
        constexpr std::uintptr_t kTraversalRva = 0x1D4CF30;
        constexpr std::uintptr_t kCaptureBeginRva = 0x28755C0;
        constexpr std::uintptr_t kDispatchRva = 0x2875600;
        constexpr std::uintptr_t kWorkerRva = 0x2875A70;
        constexpr std::uintptr_t kMergeRva = 0x2875BA0;
        constexpr std::uintptr_t kDynamicKickoffRva = 0x2875720;
        constexpr std::uintptr_t kDynamicWorkerRva = 0x28757B0;
        constexpr std::uintptr_t kDynamicJoinRva = 0x2875790;
        constexpr std::uintptr_t kAccumulatorVirtualRva = 0x281BD40;
        constexpr std::uintptr_t kAccumulatorPreambleRva = 0x281DA40;
        constexpr std::uintptr_t kAccumulationEnabledGetterRva = 0x28751D0;
        constexpr std::uintptr_t kAccumulationGuardRva = 0x2890780;
        constexpr std::uintptr_t kAccumulationEnabledFlagRva = 0x6886C58;
        constexpr std::uintptr_t kTlsIndexRva = 0x689CACC;
        constexpr std::size_t kShardCount = 64;
        constexpr std::uint8_t kAttributionCapacity = 8;
        constexpr std::size_t kDirectionalIdentityCapacity = 128;
        constexpr std::size_t kSharedCascadeReplayCapacity = 4096;
        constexpr std::array<std::uintptr_t, 4> kDirectionalTraversalReturns{
            0x290D90D,
            0x290D9CD,
            0x290D9E2,
            0x290DB92,
        };
        constexpr std::array<std::uintptr_t, 2> kFrustumTraversalReturns{
            0x293181F,
            0x29318CA,
        };
        constexpr std::uintptr_t kParabolicTraversalReturn = 0x27FF56B;

        constexpr std::array<std::uint8_t, 26> kFrameCoordinatorEntry{
            0x40, 0x55, 0x53, 0x56, 0x57,
            0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57,
            0x48, 0x8D, 0xAC, 0x24, 0x58, 0xEB, 0xFF, 0xFF,
            0xB8, 0xA8, 0x15, 0x00, 0x00,
        };
        constexpr std::array<std::uint8_t, 20> kCasterCollectorEntry{
            0x48, 0x89, 0x5C, 0x24, 0x08,
            0x48, 0x89, 0x6C, 0x24, 0x10,
            0x48, 0x89, 0x74, 0x24, 0x18,
            0x57, 0x48, 0x83, 0xEC, 0x30,
        };
        constexpr std::array<std::uint8_t, 21> kPassAppendEntry{
            0x48, 0x89, 0x5C, 0x24, 0x08,
            0x48, 0x89, 0x74, 0x24, 0x10,
            0x57, 0x48, 0x83, 0xEC, 0x30,
            0x48, 0x8B, 0xD9,
            0x41, 0x8B, 0xF8,
        };
        constexpr std::array<std::uint8_t, 30> kTraversalEntry{
            0x48, 0x89, 0x5C, 0x24, 0x08,
            0x48, 0x89, 0x6C, 0x24, 0x10,
            0x48, 0x89, 0x74, 0x24, 0x18,
            0x48, 0x89, 0x7C, 0x24, 0x20,
            0x41, 0x54, 0x41, 0x56, 0x41, 0x57,
            0x48, 0x83, 0xEC, 0x30,
        };
        constexpr std::array<std::uint8_t, 9> kCaptureBeginEntry{
            0x65, 0x48, 0x8B, 0x04, 0x25, 0x58, 0x00, 0x00, 0x00,
        };
        constexpr std::array<std::uint8_t, 15> kDispatchEntry{
            0x48, 0x89, 0x5C, 0x24, 0x08,
            0x48, 0x89, 0x74, 0x24, 0x10,
            0x57, 0x48, 0x83, 0xEC, 0x20,
        };
        constexpr std::array<std::uint8_t, 22> kWorkerEntry{
            0x48, 0x89, 0x5C, 0x24, 0x18,
            0x55, 0x56, 0x41, 0x56,
            0x48, 0x83, 0xEC, 0x20,
            0x65, 0x48, 0x8B, 0x04, 0x25, 0x58, 0x00, 0x00, 0x00,
        };
        constexpr std::array<std::uint8_t, 10> kMergeEntry{
            0x40, 0x53, 0x41, 0x56, 0x41, 0x57,
            0x48, 0x83, 0xEC, 0x20,
        };
        constexpr std::array<std::uint8_t, 15> kDynamicKickoffEntry{
            0x48, 0x89, 0x5C, 0x24, 0x08,
            0x57, 0x48, 0x83, 0xEC, 0x20,
            0xBB, 0x01, 0x00, 0x00, 0x00,
        };
        constexpr std::array<std::uint8_t, 16> kDynamicWorkerEntry{
            0x48, 0x89, 0x6C, 0x24, 0x20,
            0x56, 0x57, 0x41, 0x56,
            0x48, 0x83, 0xEC, 0x30,
            0x48, 0x8B, 0xE9,
        };
        constexpr std::array<std::uint8_t, 12> kDynamicJoinEntry{
            0x48, 0x8B, 0x0D, 0xD1, 0x14, 0x01, 0x04,
            0xE9, 0xE4, 0xA6, 0x35, 0xFF,
        };
        constexpr std::array<std::uint8_t, 19> kAccumulatorVirtualEntry{
            0x48, 0x89, 0x5C, 0x24, 0x18,
            0x48, 0x89, 0x7C, 0x24, 0x20,
            0x41, 0x56,
            0x48, 0x83, 0xEC, 0x20,
            0x45, 0x8B, 0xF0,
        };
        constexpr std::array<std::uint8_t, 15> kAccumulatorPreambleEntry{
            0x48, 0x89, 0x5C, 0x24, 0x08,
            0x48, 0x89, 0x74, 0x24, 0x10,
            0x57,
            0x48, 0x83, 0xEC, 0x20,
        };
        constexpr std::array<std::uint8_t, 8>
            kAccumulationEnabledGetterEntry{
                0x0F, 0xB6, 0x05, 0x81, 0x1A, 0x01, 0x04, 0xC3,
            };
        constexpr std::array<std::uint8_t, 15> kAccumulationGuardEntry{
            0x84, 0xC9, 0x74, 0x17,
            0x48, 0x8B, 0x05, 0x45, 0xA5, 0x00, 0x04,
            0xF0, 0xFF, 0x40, 0x34,
        };

        struct alignas(64) CounterShard final
        {
            std::atomic<DWORD> threadId{};
            std::atomic<std::uint64_t> frameCalls{};
            std::atomic<std::uint64_t> frameTicks{};
            std::atomic<std::uint64_t> collectorCalls{};
            std::atomic<std::uint64_t> collectorTicks{};
            std::atomic<std::uint64_t> passRecords{};
            std::atomic<std::uint64_t> queueCalls{};
            std::atomic<std::uint64_t> taskExecutions{};
            std::atomic<std::uint64_t> taskTicks{};
            std::atomic<std::uint64_t> drawIndexedCalls{};
            std::atomic<std::uint64_t> drawCalls{};
            std::atomic<std::uint64_t> drawIndexedInstancedCalls{};
            std::atomic<std::uint64_t> drawInstancedCalls{};
            std::atomic<std::uint64_t> drawElements{};
            std::atomic<std::uint64_t> drawInstances{};
            std::atomic<std::uint64_t> attributionOverflows{};
            std::atomic<std::uint64_t> traversalCalls{};
            std::atomic<std::uint64_t> traversalTicks{};
            std::atomic<std::uint64_t> serialCaptureCalls{};
            std::atomic<std::uint64_t> serialCaptureTicks{};
            std::atomic<std::uint64_t> dispatchCalls{};
            std::atomic<std::uint64_t> dispatchTicks{};
            std::atomic<std::uint64_t> workerCalls{};
            std::atomic<std::uint64_t> workerTicks{};
            std::atomic<std::uint64_t> mergeCalls{};
            std::atomic<std::uint64_t> mergeTicks{};
            std::atomic<std::uint64_t> dynamicKickoffs{};
            std::atomic<std::uint64_t> dynamicWorkerCalls{};
            std::atomic<std::uint64_t> dynamicWorkerTicks{};
            std::array<std::atomic<std::uint64_t>,
                kDynamicShadowWorkerLaneCount>
                dynamicWorkerLaneCalls{};
            std::array<std::atomic<std::uint64_t>,
                kDynamicShadowWorkerLaneCount>
                dynamicWorkerLaneTicks{};
            std::atomic<std::uint64_t> dynamicJoins{};
            std::atomic<std::uint64_t> dynamicLatencyTicks{};
            std::atomic<std::uint64_t> dynamicJoinTicks{};
            std::array<std::atomic<std::uint64_t>,
                kShadowTraversalHistogramBinCount>
                traversalBinCalls{};
            std::array<std::atomic<std::uint64_t>,
                kShadowTraversalHistogramBinCount>
                traversalBinTicks{};
            std::array<std::atomic<std::uint64_t>,
                kShadowTraversalHistogramBinCount>
                traversalBinCollectors{};
            std::array<std::atomic<std::uint64_t>,
                kShadowTraversalHistogramBinCount>
                traversalBinPasses{};
            std::array<std::atomic<std::uint64_t>,
                kShadowTraversalFamilyCount>
                traversalFamilyCalls{};
            std::array<std::atomic<std::uint64_t>,
                kShadowTraversalFamilyCount>
                traversalFamilyTicks{};
            std::array<std::atomic<std::uint64_t>,
                kShadowTraversalFamilyCount>
                traversalFamilyCollectors{};
            std::array<std::atomic<std::uint64_t>,
                kShadowTraversalFamilyCount>
                traversalFamilyPasses{};
            std::atomic<std::uint64_t> maximumTraversalTicks{};
            std::atomic<std::uint64_t> maximumTraversalCollectors{};
            std::atomic<std::uint64_t> maximumTraversalPasses{};
            std::array<std::atomic<std::uint64_t>,
                kDirectionalTraversalCallsiteCount>
                directionalCallsiteCalls{};
            std::array<std::atomic<std::uint64_t>,
                kDirectionalTraversalCallsiteCount>
                directionalCallsiteCollectors{};
            std::array<std::atomic<std::uint64_t>,
                kDirectionalTraversalCallsiteCount>
                directionalCallsitePasses{};
            std::array<std::atomic<std::uint64_t>,
                kDirectionalTraversalCallsiteCount>
                directionalCallsiteTicks{};
            std::array<std::atomic<std::uint64_t>,
                kDirectionalTraversalCallsiteCount>
                directionalCallsiteVirtualTicks{};
            std::array<std::atomic<std::uint64_t>,
                kDirectionalTraversalCallsiteCount>
                directionalCallsitePreambleTicks{};
            std::array<std::atomic<std::uint64_t>,
                kDirectionalTraversalCallsiteCount>
                directionalCallsiteVirtualEvents{};
            std::array<std::atomic<std::uint64_t>,
                kDirectionalTraversalCallsiteCount>
                directionalCallsitePreambleEvents{};
            std::array<std::atomic<std::uint64_t>,
                kDirectionalTraversalCallsiteCount>
                directionalCallsiteAcceptedEvents{};
            std::array<std::atomic<std::uint64_t>,
                kDirectionalTraversalCallsiteCount>
                directionalCallsiteRejectedEvents{};
            std::atomic<std::uint64_t> directionalPairFrames{};
            std::atomic<std::uint64_t> directionalMatchedEntries{};
            std::atomic<std::uint64_t> directionalMinimumEntries{};
            std::atomic<std::uint64_t> directionalExactSetFrames{};
            std::atomic<std::uint64_t> directionalExactOrderFrames{};
            std::atomic<std::uint64_t> directionalIdentityDrops{};
            std::atomic<std::uint64_t> directionalExtraSamples{};
            std::atomic<std::uint64_t> directionalEventPairFrames{};
            std::atomic<std::uint64_t> directionalExactEventFrames{};
            std::atomic<std::uint64_t> directionalExactTokenSetFrames{};
            std::atomic<std::uint64_t> directionalExactObjectSetFrames{};
            std::atomic<std::uint64_t> directionalFirstEvents{};
            std::atomic<std::uint64_t> directionalSecondEvents{};
            std::atomic<std::uint64_t> directionalPreambleEvents{};
            std::atomic<std::uint64_t> directionalVirtualEvents{};
            std::atomic<std::uint64_t> directionalEventDrops{};
            std::atomic<std::uint64_t> scopedDirectionalActivations{};
            std::atomic<std::uint64_t> scopedDirectionalRestores{};
            std::atomic<std::uint64_t> scopedDirectionalFallbacks{};
            std::atomic<std::uint64_t> sharedCascadeCaptures{};
            std::atomic<std::uint64_t> sharedCascadeReplays{};
            std::atomic<std::uint64_t> sharedCascadeFallbacks{};
            std::atomic<std::uint64_t> sharedCascadeOverflows{};
        };

        enum class ShadowTraversalFamily : std::uint8_t
        {
            directional,
            frustumFocus,
            parabolic,
            unknown,
        };

        enum class DirectionalEventKind : std::uint8_t
        {
            accumulatorVirtual,
            accumulatorPreamble,
        };

        struct SharedCascadeReplayEvent final
        {
            std::uintptr_t value{};
            std::uint32_t lane{};
            DirectionalEventKind kind{};
            bool resetTlsBefore{};
        };

        struct SharedCascadeReplayState final
        {
            std::array<SharedCascadeReplayEvent,
                kSharedCascadeReplayCapacity>
                events{};
            std::size_t eventCount{};
            std::uintptr_t firstAccumulator{};
            std::uintptr_t directionalOwner{};
            std::uintptr_t* cachedTlsSlot{};
            bool capturing{};
            bool ready{};
            bool overflow{};
            bool replaying{};
            bool replayed{};
        };

        struct TraversalScope final
        {
            ShadowTraversalFamily family{ ShadowTraversalFamily::unknown };
            std::uint64_t startTicks{};
            std::uint64_t collectorCalls{};
            std::uint64_t passRecords{};
            std::size_t directionalCallsite{ SIZE_MAX };
            std::array<std::uintptr_t, kDirectionalIdentityCapacity>
                identities{};
            std::size_t identityCount{};
            std::uint64_t identityDrops{};
            std::size_t eventCount{};
            std::uint64_t virtualEventCount{};
            std::uint64_t preambleEventCount{};
            std::uint64_t eventHashA{};
            std::uint64_t eventHashB{};
            std::uint64_t eventTokenSetHashA{};
            std::uint64_t eventTokenSetHashB{};
            std::uint64_t eventObjectSetHashA{};
            std::uint64_t eventObjectSetHashB{};
            std::uint64_t virtualCallbackTicks{};
            std::uint64_t preambleCallbackTicks{};
            std::uint64_t acceptedVirtualEvents{};
            std::uint64_t rejectedVirtualEvents{};
        };

        struct DirectionalTraversalSample final
        {
            std::size_t callsite{ SIZE_MAX };
            std::array<std::uintptr_t, kDirectionalIdentityCapacity>
                identities{};
            std::size_t identityCount{};
            std::uint64_t identityDrops{};
            std::size_t eventCount{};
            std::uint64_t virtualEventCount{};
            std::uint64_t preambleEventCount{};
            std::uint64_t eventHashA{};
            std::uint64_t eventHashB{};
            std::uint64_t eventTokenSetHashA{};
            std::uint64_t eventTokenSetHashB{};
            std::uint64_t eventObjectSetHashA{};
            std::uint64_t eventObjectSetHashB{};
        };

        enum class AttributionKind : std::uint8_t
        {
            frame,
            collector,
            task,
        };

        struct ThreadAttribution final
        {
            CounterShard* shard{};
            std::array<AttributionKind, kAttributionCapacity> stack{};
            std::uint8_t depth{};
            std::uint8_t collectorDepth{};
            std::uint8_t taskDepth{};
            std::array<std::uint64_t, kAttributionCapacity> taskStartTicks{};
            std::uint64_t captureStartTicks{};
            std::uint64_t dynamicStartTicks{};
            std::array<TraversalScope, kAttributionCapacity> traversals{};
            std::uint8_t traversalDepth{};
            std::array<DirectionalTraversalSample,
                kDirectionalTraversalCallsiteCount>
                directionalSamples{};
            std::size_t directionalSampleCount{};
            SharedCascadeReplayState sharedCascadeReplay{};
        };

        using FrameCoordinatorFunction = void(__fastcall*)(std::uintptr_t);
        using CasterCollectorFunction = std::uint64_t(__fastcall*)(
            std::uintptr_t,
            std::uintptr_t,
            std::uintptr_t,
            std::uint64_t);
        using PassAppendFunction = void(__fastcall*)(
            std::uintptr_t,
            std::uintptr_t,
            std::uint32_t);
        using TraversalFunction = void(__fastcall*)(
            std::uintptr_t,
            std::uintptr_t);
        using UnaryFunction = void(__fastcall*)(std::uintptr_t);
        using NullaryFunction = void(__fastcall*)();
        using AccumulatorVirtualFunction = std::uint8_t(__fastcall*)(
            std::uintptr_t,
            std::uintptr_t,
            std::uint32_t);
        using AccumulatorPreambleFunction = void(__fastcall*)(
            std::uintptr_t,
            std::uintptr_t);
        using BooleanGetterFunction = std::uint8_t(__fastcall*)();
        using BooleanSetterFunction = void(__fastcall*)(std::uint8_t);

        std::array<CounterShard, kShardCount> counterShards{};
        thread_local ThreadAttribution threadAttribution{};
        std::atomic<std::uint32_t> profilerLevel{};
        std::atomic_bool hooksInstalled{};
        std::atomic_bool stageHooksInstalled{};
        std::atomic_bool eventHooksInstalled{};
        std::atomic_bool scopedDirectionalAccumulationEnabled{};
        std::atomic_bool sharedCascadeReplayEnabled{};
        std::atomic<std::uint64_t> droppedThreads{};
        std::uintptr_t profilerModuleBase{};
        FrameCoordinatorFunction originalFrameCoordinator{};
        CasterCollectorFunction originalCasterCollector{};
        PassAppendFunction originalPassAppend{};
        TraversalFunction originalTraversal{};
        UnaryFunction originalCaptureBegin{};
        NullaryFunction originalDispatch{};
        UnaryFunction originalWorker{};
        NullaryFunction originalMerge{};
        UnaryFunction originalDynamicKickoff{};
        UnaryFunction originalDynamicWorker{};
        NullaryFunction originalDynamicJoin{};
        AccumulatorVirtualFunction originalAccumulatorVirtual{};
        AccumulatorPreambleFunction originalAccumulatorPreamble{};
        BooleanGetterFunction accumulationEnabledGetter{};
        BooleanSetterFunction accumulationGuard{};
        std::uint8_t* accumulationEnabledFlag{};
        const DWORD* tlsIndex{};

        [[nodiscard]] bool executableRange(
            const void* address,
            const std::size_t size) noexcept
        {
            if (!address || size == 0) {
                return false;
            }
            MEMORY_BASIC_INFORMATION information{};
            if (VirtualQuery(address, &information, sizeof(information)) !=
                    sizeof(information) ||
                information.State != MEM_COMMIT ||
                (information.Protect & (PAGE_GUARD | PAGE_NOACCESS)) != 0) {
                return false;
            }
            constexpr DWORD executableMask = PAGE_EXECUTE |
                PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE |
                PAGE_EXECUTE_WRITECOPY;
            if ((information.Protect & executableMask) == 0) {
                return false;
            }
            const auto start = reinterpret_cast<std::uintptr_t>(address);
            const auto region = reinterpret_cast<std::uintptr_t>(
                information.BaseAddress);
            return start >= region && start <= UINTPTR_MAX - size &&
                start + size <= region + information.RegionSize;
        }

        [[nodiscard]] bool accessibleRange(
            const void* address,
            const std::size_t size,
            const bool requireWrite) noexcept
        {
            if (!address || size == 0) {
                return false;
            }
            MEMORY_BASIC_INFORMATION information{};
            if (VirtualQuery(address, &information, sizeof(information)) !=
                    sizeof(information) ||
                information.State != MEM_COMMIT ||
                (information.Protect & (PAGE_GUARD | PAGE_NOACCESS)) != 0) {
                return false;
            }
            if (requireWrite) {
                constexpr DWORD writableMask = PAGE_READWRITE |
                    PAGE_WRITECOPY | PAGE_EXECUTE_READWRITE |
                    PAGE_EXECUTE_WRITECOPY;
                if ((information.Protect & writableMask) == 0) {
                    return false;
                }
            }
            const auto start = reinterpret_cast<std::uintptr_t>(address);
            const auto region = reinterpret_cast<std::uintptr_t>(
                information.BaseAddress);
            return start >= region && start <= UINTPTR_MAX - size &&
                start + size <= region + information.RegionSize;
        }

        [[nodiscard]] std::uintptr_t* resolveEngineTlsCacheSlot() noexcept
        {
            if (!tlsIndex || !accessibleRange(tlsIndex, sizeof(*tlsIndex), false)) {
                return nullptr;
            }
            const auto index = *tlsIndex;
            auto* base = static_cast<std::byte*>(TlsGetValue(index));
            if (!base) {
                return nullptr;
            }
            auto* slot = reinterpret_cast<std::uintptr_t*>(base + 0x1538);
            return accessibleRange(slot, sizeof(*slot), true) ? slot : nullptr;
        }

        template <std::size_t Size>
        [[nodiscard]] bool verifyEntry(
            const char* name,
            const std::uintptr_t rva,
            const void* address,
            const std::array<std::uint8_t, Size>& expected) noexcept
        {
            const auto executable = executableRange(address, expected.size());
            const auto matches = executable &&
                std::memcmp(address, expected.data(), expected.size()) == 0;
            if (matches) {
                return true;
            }
            std::array<std::uint64_t, 4> liveWords{};
            std::array<std::uint64_t, 4> expectedWords{};
            std::memcpy(
                expectedWords.data(),
                expected.data(),
                (std::min)(expected.size(), sizeof(expectedWords)));
            if (executable) {
                std::memcpy(
                    liveWords.data(),
                    address,
                    (std::min)(expected.size(), sizeof(liveWords)));
            }
            logging::critical(
                "Shadow profiler {} identity failed at RVA 0x{:X}: executable={}, size={}, live=[{:016X} {:016X} {:016X} {:016X}], expected=[{:016X} {:016X} {:016X} {:016X}].",
                name,
                rva,
                executable,
                expected.size(),
                liveWords[0],
                liveWords[1],
                liveWords[2],
                liveWords[3],
                expectedWords[0],
                expectedWords[1],
                expectedWords[2],
                expectedWords[3]);
            return false;
        }

        [[nodiscard]] CounterShard* shard() noexcept
        {
            if (threadAttribution.shard) {
                return threadAttribution.shard;
            }
            const auto threadId = GetCurrentThreadId();
            for (auto& candidate : counterShards) {
                auto owner = candidate.threadId.load(std::memory_order_acquire);
                if (owner == threadId) {
                    threadAttribution.shard = &candidate;
                    return &candidate;
                }
                if (owner == 0 && candidate.threadId.compare_exchange_strong(
                        owner,
                        threadId,
                        std::memory_order_acq_rel,
                        std::memory_order_relaxed)) {
                    threadAttribution.shard = &candidate;
                    return &candidate;
                }
            }
            droppedThreads.fetch_add(1, std::memory_order_relaxed);
            return nullptr;
        }

        [[nodiscard]] bool enabled() noexcept
        {
            return profilerLevel.load(std::memory_order_relaxed) != 0;
        }

        [[nodiscard]] std::size_t directionalCallsiteIndex(
            const std::uintptr_t rva) noexcept
        {
            const auto found = std::find(
                kDirectionalTraversalReturns.begin(),
                kDirectionalTraversalReturns.end(),
                rva);
            return found == kDirectionalTraversalReturns.end() ?
                SIZE_MAX :
                static_cast<std::size_t>(
                    found - kDirectionalTraversalReturns.begin());
        }

        [[nodiscard]] ShadowTraversalFamily classifyTraversal(
            const std::uintptr_t returnAddress) noexcept
        {
            if (!profilerModuleBase || returnAddress < profilerModuleBase) {
                return ShadowTraversalFamily::unknown;
            }
            const auto rva = returnAddress - profilerModuleBase;
            if (directionalCallsiteIndex(rva) != SIZE_MAX) {
                return ShadowTraversalFamily::directional;
            }
            if (std::find(
                    kFrustumTraversalReturns.begin(),
                    kFrustumTraversalReturns.end(),
                    rva) != kFrustumTraversalReturns.end()) {
                return ShadowTraversalFamily::frustumFocus;
            }
            return rva == kParabolicTraversalReturn ?
                ShadowTraversalFamily::parabolic :
                ShadowTraversalFamily::unknown;
        }

        [[nodiscard]] std::size_t traversalBin(
            const std::uint64_t collectorCalls) noexcept
        {
            if (collectorCalls == 0) {
                return 0;
            }
            if (collectorCalls <= 15) {
                return 1;
            }
            if (collectorCalls <= 31) {
                return 2;
            }
            if (collectorCalls <= 63) {
                return 3;
            }
            if (collectorCalls <= 127) {
                return 4;
            }
            if (collectorCalls <= 255) {
                return 5;
            }
            if (collectorCalls <= 511) {
                return 6;
            }
            if (collectorCalls <= 1023) {
                return 7;
            }
            return 8;
        }

        void updateMaximum(
            std::atomic<std::uint64_t>& destination,
            const std::uint64_t value) noexcept
        {
            auto current = destination.load(std::memory_order_relaxed);
            while (current < value && !destination.compare_exchange_weak(
                       current,
                       value,
                       std::memory_order_relaxed,
                       std::memory_order_relaxed)) {
            }
        }

        void finishDirectionalFrame(CounterShard* counters) noexcept
        {
            if (!counters || threadAttribution.directionalSampleCount < 2) {
                return;
            }
            const auto& first = threadAttribution.directionalSamples[0];
            const auto& second = threadAttribution.directionalSamples[1];
            std::uint64_t matched{};
            for (std::size_t firstIndex = 0;
                 firstIndex < first.identityCount;
                 ++firstIndex) {
                for (std::size_t secondIndex = 0;
                     secondIndex < second.identityCount;
                     ++secondIndex) {
                    if (first.identities[firstIndex] ==
                        second.identities[secondIndex]) {
                        ++matched;
                        break;
                    }
                }
            }
            const auto minimum = (std::min)(
                first.identityCount,
                second.identityCount);
            auto sameOrder = first.identityCount == second.identityCount;
            if (sameOrder) {
                for (std::size_t index = 0;
                     index < first.identityCount;
                     ++index) {
                    if (first.identities[index] != second.identities[index]) {
                        sameOrder = false;
                        break;
                    }
                }
            }
            counters->directionalPairFrames.fetch_add(
                1,
                std::memory_order_relaxed);
            counters->directionalMatchedEntries.fetch_add(
                matched,
                std::memory_order_relaxed);
            counters->directionalMinimumEntries.fetch_add(
                minimum,
                std::memory_order_relaxed);
            if (first.identityCount == second.identityCount &&
                matched == minimum) {
                counters->directionalExactSetFrames.fetch_add(
                    1,
                    std::memory_order_relaxed);
            }
            if (sameOrder) {
                counters->directionalExactOrderFrames.fetch_add(
                    1,
                    std::memory_order_relaxed);
            }
            auto drops = std::uint64_t{};
            for (std::size_t index = 0;
                 index < threadAttribution.directionalSampleCount;
                 ++index) {
                drops += threadAttribution.directionalSamples[index]
                             .identityDrops;
            }
            counters->directionalIdentityDrops.fetch_add(
                drops,
                std::memory_order_relaxed);
            if (threadAttribution.directionalSampleCount > 2) {
                counters->directionalExtraSamples.fetch_add(
                    threadAttribution.directionalSampleCount - 2,
                    std::memory_order_relaxed);
            }
            if (!eventHooksInstalled.load(std::memory_order_relaxed)) {
                return;
            }
            counters->directionalEventPairFrames.fetch_add(
                1,
                std::memory_order_relaxed);
            counters->directionalFirstEvents.fetch_add(
                first.eventCount,
                std::memory_order_relaxed);
            counters->directionalSecondEvents.fetch_add(
                second.eventCount,
                std::memory_order_relaxed);
            const auto eventCountsMatch =
                first.eventCount == second.eventCount &&
                first.virtualEventCount == second.virtualEventCount &&
                first.preambleEventCount == second.preambleEventCount;
            const auto eventStreamsMatch = eventCountsMatch &&
                first.eventHashA == second.eventHashA &&
                first.eventHashB == second.eventHashB;
            if (eventStreamsMatch) {
                counters->directionalExactEventFrames.fetch_add(
                    1,
                    std::memory_order_relaxed);
            }
            const auto tokenSetsMatch = eventCountsMatch &&
                first.eventTokenSetHashA == second.eventTokenSetHashA &&
                first.eventTokenSetHashB == second.eventTokenSetHashB;
            if (tokenSetsMatch) {
                counters->directionalExactTokenSetFrames.fetch_add(
                    1,
                    std::memory_order_relaxed);
            }
            const auto objectSetsMatch = eventCountsMatch &&
                first.eventObjectSetHashA == second.eventObjectSetHashA &&
                first.eventObjectSetHashB == second.eventObjectSetHashB;
            if (objectSetsMatch) {
                counters->directionalExactObjectSetFrames.fetch_add(
                    1,
                    std::memory_order_relaxed);
            }
            counters->directionalPreambleEvents.fetch_add(
                first.preambleEventCount + second.preambleEventCount,
                std::memory_order_relaxed);
            counters->directionalVirtualEvents.fetch_add(
                first.virtualEventCount + second.virtualEventCount,
                std::memory_order_relaxed);
        }

        [[nodiscard]] std::uint64_t mixDirectionalEventToken(
            std::uint64_t value) noexcept
        {
            value += 0x9E3779B97F4A7C15ULL;
            value = (value ^ (value >> 30U)) * 0xBF58476D1CE4E5B9ULL;
            value = (value ^ (value >> 27U)) * 0x94D049BB133111EBULL;
            return value ^ (value >> 31U);
        }

        void recordDirectionalEvent(
            const DirectionalEventKind kind,
            const std::uintptr_t value,
            const std::uint32_t lane) noexcept
        {
            if (!enabled() || threadAttribution.traversalDepth == 0) {
                return;
            }
            auto& traversal = threadAttribution.traversals[
                threadAttribution.traversalDepth - 1];
            if (traversal.family != ShadowTraversalFamily::directional) {
                return;
            }
            const auto token = value ^
                (static_cast<std::uint64_t>(kind) << 61U) ^
                (static_cast<std::uint64_t>(lane) << 48U);
            if (traversal.eventCount == 0) {
                traversal.eventHashA = 1469598103934665603ULL;
                traversal.eventHashB = 0x9E3779B97F4A7C15ULL;
            }
            traversal.eventHashA ^= token;
            traversal.eventHashA *= 1099511628211ULL;
            traversal.eventHashB = std::rotl(
                traversal.eventHashB ^
                    (token + 0xD6E8FEB86659FD93ULL),
                27);
            const auto mixedToken = mixDirectionalEventToken(token);
            traversal.eventTokenSetHashA += mixedToken;
            traversal.eventTokenSetHashB ^= mixedToken;
            const auto objectToken = value ^
                (static_cast<std::uint64_t>(kind) << 61U);
            const auto mixedObject = mixDirectionalEventToken(objectToken);
            traversal.eventObjectSetHashA += mixedObject;
            traversal.eventObjectSetHashB ^= mixedObject;
            ++traversal.eventCount;
            if (kind == DirectionalEventKind::accumulatorPreamble) {
                ++traversal.preambleEventCount;
            } else {
                ++traversal.virtualEventCount;
            }
        }

        void captureSharedCascadeReplayEvent(
            const DirectionalEventKind kind,
            const std::uintptr_t value,
            const std::uint32_t lane) noexcept
        {
            auto& replay = threadAttribution.sharedCascadeReplay;
            if (!replay.capturing || replay.replaying || replay.overflow) {
                return;
            }
            if (replay.eventCount >= replay.events.size()) {
                replay.overflow = true;
                replay.ready = false;
                return;
            }
            auto& event = replay.events[replay.eventCount++];
            event = {
                .value = value,
                .lane = lane,
                .kind = kind,
                .resetTlsBefore = replay.cachedTlsSlot &&
                    *replay.cachedTlsSlot == 0,
            };
        }

        struct AccumulatorReplayIdentity final
        {
            std::uintptr_t owner{};
            std::uint32_t splitIndex{};
            std::uint8_t mode{};
        };

        [[nodiscard]] bool readAccumulatorReplayIdentity(
            const std::uintptr_t accumulator,
            AccumulatorReplayIdentity& identity) noexcept
        {
            constexpr std::uintptr_t indexOffset = 0xF6B0;
            constexpr std::uintptr_t ownerOffset = 0xF6B8;
            constexpr std::uintptr_t modeOffset = 0xF6DC;
            if (accumulator == 0 ||
                accumulator > UINTPTR_MAX - modeOffset - 1 ||
                !accessibleRange(
                    reinterpret_cast<const void*>(accumulator + indexOffset),
                    sizeof(identity.splitIndex),
                    false) ||
                !accessibleRange(
                    reinterpret_cast<const void*>(accumulator + ownerOffset),
                    sizeof(identity.owner),
                    false) ||
                !accessibleRange(
                    reinterpret_cast<const void*>(accumulator + modeOffset),
                    sizeof(identity.mode),
                    false)) {
                return false;
            }
            std::memcpy(
                &identity.splitIndex,
                reinterpret_cast<const void*>(accumulator + indexOffset),
                sizeof(identity.splitIndex));
            std::memcpy(
                &identity.owner,
                reinterpret_cast<const void*>(accumulator + ownerOffset),
                sizeof(identity.owner));
            std::memcpy(
                &identity.mode,
                reinterpret_cast<const void*>(accumulator + modeOffset),
                sizeof(identity.mode));
            return identity.owner != 0;
        }

        void resetSharedCascadeReplayFrame() noexcept
        {
            auto& replay = threadAttribution.sharedCascadeReplay;
            replay.eventCount = 0;
            replay.firstAccumulator = 0;
            replay.directionalOwner = 0;
            replay.cachedTlsSlot = nullptr;
            replay.capturing = false;
            replay.ready = false;
            replay.overflow = false;
            replay.replaying = false;
            replay.replayed = false;
        }

        class ScopedDirectionalAccumulationGate final
        {
        public:
            ScopedDirectionalAccumulationGate(
                const ShadowTraversalFamily family,
                CounterShard* counters) noexcept :
                counters_(counters)
            {
                if (family != ShadowTraversalFamily::directional ||
                    !scopedDirectionalAccumulationEnabled.load(
                        std::memory_order_acquire)) {
                    return;
                }
                if (!accumulationEnabledFlag) {
                    if (counters_) {
                        counters_->scopedDirectionalFallbacks.fetch_add(
                            1,
                            std::memory_order_relaxed);
                    }
                    return;
                }
                original_ = *accumulationEnabledFlag;
                if (original_ == 0) {
                    *accumulationEnabledFlag = 1;
                    ownsRestore_ = true;
                    if (counters_) {
                        counters_->scopedDirectionalActivations.fetch_add(
                            1,
                            std::memory_order_relaxed);
                    }
                }
            }

            ~ScopedDirectionalAccumulationGate()
            {
                if (!ownsRestore_) {
                    return;
                }
                *accumulationEnabledFlag = original_;
                if (counters_) {
                    counters_->scopedDirectionalRestores.fetch_add(
                        1,
                        std::memory_order_relaxed);
                }
            }

            ScopedDirectionalAccumulationGate(
                const ScopedDirectionalAccumulationGate&) = delete;
            ScopedDirectionalAccumulationGate& operator=(
                const ScopedDirectionalAccumulationGate&) = delete;

        private:
            CounterShard* counters_{};
            std::uint8_t original_{};
            bool ownsRestore_{};
        };

        void push(const AttributionKind kind) noexcept
        {
            if (threadAttribution.depth >= kAttributionCapacity) {
                if (auto* counters = shard()) {
                    counters->attributionOverflows.fetch_add(
                        1,
                        std::memory_order_relaxed);
                }
                return;
            }
            threadAttribution.stack[threadAttribution.depth++] = kind;
            if (kind == AttributionKind::collector) {
                ++threadAttribution.collectorDepth;
            } else if (kind == AttributionKind::task) {
                ++threadAttribution.taskDepth;
            }
        }

        void pop(const AttributionKind kind) noexcept
        {
            if (threadAttribution.depth == 0) {
                return;
            }
            --threadAttribution.depth;
            if (kind == AttributionKind::collector &&
                threadAttribution.collectorDepth != 0) {
                --threadAttribution.collectorDepth;
            } else if (kind == AttributionKind::task &&
                       threadAttribution.taskDepth != 0) {
                --threadAttribution.taskDepth;
            }
        }

        void __fastcall hookFrameCoordinator(const std::uintptr_t owner) noexcept
        {
            if (!originalFrameCoordinator) {
                return;
            }
            const auto featureEnabled =
                sharedCascadeReplayEnabled.load(std::memory_order_acquire);
            if (!enabled() && !featureEnabled) {
                originalFrameCoordinator(owner);
                return;
            }
            auto* counters = shard();
            resetSharedCascadeReplayFrame();
            if (!enabled()) {
                originalFrameCoordinator(owner);
                const auto& replay = threadAttribution.sharedCascadeReplay;
                if (counters && replay.ready && !replay.replayed) {
                    counters->sharedCascadeFallbacks.fetch_add(
                        1,
                        std::memory_order_relaxed);
                }
                return;
            }
            const auto start = __rdtsc();
            threadAttribution.directionalSampleCount = 0;
            push(AttributionKind::frame);
            originalFrameCoordinator(owner);
            pop(AttributionKind::frame);
            finishDirectionalFrame(counters);
            const auto& replay = threadAttribution.sharedCascadeReplay;
            if (counters && replay.ready && !replay.replayed) {
                counters->sharedCascadeFallbacks.fetch_add(
                    1,
                    std::memory_order_relaxed);
            }
            if (counters) {
                counters->frameCalls.fetch_add(1, std::memory_order_relaxed);
                counters->frameTicks.fetch_add(
                    __rdtsc() - start,
                    std::memory_order_relaxed);
            }
        }

        std::uint64_t __fastcall hookCasterCollector(
            const std::uintptr_t accumulator,
            const std::uintptr_t geometry,
            const std::uintptr_t shaderProperty,
            const std::uint64_t lane) noexcept
        {
            if (!originalCasterCollector) {
                return 0;
            }
            if (!enabled()) {
                return originalCasterCollector(
                    accumulator, geometry, shaderProperty, lane);
            }
            if (threadAttribution.traversalDepth != 0) {
                auto& traversal = threadAttribution.traversals[
                    threadAttribution.traversalDepth - 1];
                ++traversal.collectorCalls;
                if (traversal.family ==
                        ShadowTraversalFamily::directional &&
                    geometry != 0) {
                    if (traversal.identityCount <
                        traversal.identities.size()) {
                        traversal.identities[traversal.identityCount++] =
                            geometry;
                    } else {
                        ++traversal.identityDrops;
                    }
                }
            }
            auto* counters = shard();
            const auto start = __rdtsc();
            push(AttributionKind::collector);
            const auto result = originalCasterCollector(
                accumulator, geometry, shaderProperty, lane);
            pop(AttributionKind::collector);
            if (counters) {
                counters->collectorCalls.fetch_add(
                    1,
                    std::memory_order_relaxed);
                counters->collectorTicks.fetch_add(
                    __rdtsc() - start,
                    std::memory_order_relaxed);
            }
            return result;
        }

        void __fastcall hookPassAppend(
            const std::uintptr_t destination,
            const std::uintptr_t pass,
            const std::uint32_t flags) noexcept
        {
            if (!originalPassAppend) {
                return;
            }
            if (enabled() && threadAttribution.collectorDepth != 0) {
                if (threadAttribution.traversalDepth != 0) {
                    ++threadAttribution.traversals[
                        threadAttribution.traversalDepth - 1].passRecords;
                }
                if (auto* counters = shard()) {
                    counters->passRecords.fetch_add(
                        1,
                        std::memory_order_relaxed);
                }
            }
            originalPassAppend(destination, pass, flags);
        }

        std::uint8_t __fastcall hookAccumulatorVirtual(
            const std::uintptr_t accumulator,
            const std::uintptr_t object,
            const std::uint32_t lane) noexcept
        {
            if (!originalAccumulatorVirtual) {
                return 0;
            }
            captureSharedCascadeReplayEvent(
                DirectionalEventKind::accumulatorVirtual,
                object,
                lane);
            recordDirectionalEvent(
                DirectionalEventKind::accumulatorVirtual,
                object,
                lane);
            const auto startTicks = __rdtsc();
            const auto result = originalAccumulatorVirtual(
                accumulator,
                object,
                lane);
            const auto endTicks = __rdtsc();
            if (enabled() && threadAttribution.traversalDepth != 0) {
                auto& traversal = threadAttribution.traversals[
                    threadAttribution.traversalDepth - 1];
                if (traversal.family == ShadowTraversalFamily::directional) {
                    traversal.virtualCallbackTicks += endTicks - startTicks;
                    if (result != 0) {
                        ++traversal.acceptedVirtualEvents;
                    } else {
                        ++traversal.rejectedVirtualEvents;
                    }
                }
            }
            return result;
        }

        void __fastcall hookAccumulatorPreamble(
            const std::uintptr_t accumulator,
            const std::uintptr_t node) noexcept
        {
            if (!originalAccumulatorPreamble) {
                return;
            }
            captureSharedCascadeReplayEvent(
                DirectionalEventKind::accumulatorPreamble,
                node,
                0);
            recordDirectionalEvent(
                DirectionalEventKind::accumulatorPreamble,
                node,
                0);
            const auto startTicks = __rdtsc();
            originalAccumulatorPreamble(accumulator, node);
            const auto endTicks = __rdtsc();
            if (enabled() && threadAttribution.traversalDepth != 0) {
                auto& traversal = threadAttribution.traversals[
                    threadAttribution.traversalDepth - 1];
                if (traversal.family == ShadowTraversalFamily::directional) {
                    traversal.preambleCallbackTicks += endTicks - startTicks;
                }
            }
        }

        [[nodiscard]] bool replaySharedDirectionalCascade(
            const std::uintptr_t accumulator) noexcept
        {
            auto& replay = threadAttribution.sharedCascadeReplay;
            if (!replay.ready || replay.replayed || replay.overflow ||
                replay.eventCount == 0 || !replay.cachedTlsSlot ||
                !accumulationEnabledGetter || !accumulationGuard ||
                !originalAccumulatorVirtual || !originalAccumulatorPreamble ||
                !originalCaptureBegin || !originalDispatch) {
                return false;
            }

            AccumulatorReplayIdentity firstIdentity{};
            AccumulatorReplayIdentity secondIdentity{};
            if (!readAccumulatorReplayIdentity(
                    replay.firstAccumulator,
                    firstIdentity) ||
                !readAccumulatorReplayIdentity(accumulator, secondIdentity) ||
                replay.firstAccumulator == accumulator ||
                firstIdentity.owner != replay.directionalOwner ||
                secondIdentity.owner != replay.directionalOwner ||
                firstIdentity.splitIndex != 0 ||
                secondIdentity.splitIndex != 1 ||
                firstIdentity.mode != 1 || secondIdentity.mode != 1) {
                return false;
            }

            replay.replaying = true;
            const auto useStockWorkers = accumulationEnabledGetter() != 0;
            if (useStockWorkers) {
                originalCaptureBegin(accumulator);
            }
            accumulationGuard(1);
            for (std::size_t index = 0; index < replay.eventCount; ++index) {
                const auto& event = replay.events[index];
                if (event.resetTlsBefore) {
                    *replay.cachedTlsSlot = 0;
                }
                if (event.kind == DirectionalEventKind::accumulatorVirtual) {
                    (void)hookAccumulatorVirtual(
                        accumulator,
                        event.value,
                        event.lane);
                } else {
                    hookAccumulatorPreamble(accumulator, event.value);
                }
            }
            *replay.cachedTlsSlot = 0;
            accumulationGuard(0);
            if (useStockWorkers) {
                originalDispatch();
            }
            replay.replaying = false;
            replay.replayed = true;
            replay.ready = false;
            return true;
        }

        void executeTraversalWithSharedReplay(
            const std::uintptr_t owner,
            const std::uintptr_t accumulator,
            const ShadowTraversalFamily family,
            const std::size_t callsite,
            CounterShard* counters) noexcept
        {
            const auto featureEnabled =
                sharedCascadeReplayEnabled.load(std::memory_order_acquire) &&
                stageHooksInstalled.load(std::memory_order_acquire) &&
                eventHooksInstalled.load(std::memory_order_acquire);
            if (!featureEnabled ||
                family != ShadowTraversalFamily::directional ||
                callsite != 2) {
                originalTraversal(owner, accumulator);
                return;
            }

            auto& replay = threadAttribution.sharedCascadeReplay;
            if (!replay.ready && !replay.replayed && !replay.overflow &&
                replay.eventCount == 0) {
                AccumulatorReplayIdentity identity{};
                replay.cachedTlsSlot = resolveEngineTlsCacheSlot();
                if (!replay.cachedTlsSlot || !accumulationEnabledGetter ||
                    !readAccumulatorReplayIdentity(accumulator, identity) ||
                    identity.splitIndex != 0 || identity.mode != 1) {
                    if (counters) {
                        counters->sharedCascadeFallbacks.fetch_add(
                            1,
                            std::memory_order_relaxed);
                    }
                    originalTraversal(owner, accumulator);
                    return;
                }
                replay.firstAccumulator = accumulator;
                replay.directionalOwner = identity.owner;
                replay.capturing = true;
                originalTraversal(owner, accumulator);
                replay.capturing = false;
                replay.ready = !replay.overflow && replay.eventCount != 0;
                if (counters) {
                    if (replay.overflow) {
                        counters->sharedCascadeOverflows.fetch_add(
                            1,
                            std::memory_order_relaxed);
                    } else if (replay.ready) {
                        counters->sharedCascadeCaptures.fetch_add(
                            1,
                            std::memory_order_relaxed);
                    }
                }
                return;
            }

            if (replaySharedDirectionalCascade(accumulator)) {
                if (counters) {
                    counters->sharedCascadeReplays.fetch_add(
                        1,
                        std::memory_order_relaxed);
                }
                return;
            }

            if (counters) {
                counters->sharedCascadeFallbacks.fetch_add(
                    1,
                    std::memory_order_relaxed);
            }
            originalTraversal(owner, accumulator);
        }

        void __fastcall hookTraversal(
            const std::uintptr_t owner,
            const std::uintptr_t accumulator) noexcept
        {
            if (!originalTraversal) {
                return;
            }
            const auto returnAddress = reinterpret_cast<std::uintptr_t>(
                _ReturnAddress());
            const auto family = classifyTraversal(returnAddress);
            const auto callsite =
                family == ShadowTraversalFamily::directional ?
                directionalCallsiteIndex(
                    returnAddress - profilerModuleBase) :
                SIZE_MAX;
            auto* counters = shard();
            const ScopedDirectionalAccumulationGate scopedAccumulation(
                family,
                counters);
            if (!enabled()) {
                executeTraversalWithSharedReplay(
                    owner,
                    accumulator,
                    family,
                    callsite,
                    counters);
                return;
            }
            if (family == ShadowTraversalFamily::unknown ||
                threadAttribution.traversalDepth >= kAttributionCapacity) {
                originalTraversal(owner, accumulator);
                return;
            }
            auto& scope = threadAttribution.traversals[
                threadAttribution.traversalDepth++];
            scope = {
                .family = family,
                .startTicks = __rdtsc(),
                .directionalCallsite = callsite,
            };
            executeTraversalWithSharedReplay(
                owner,
                accumulator,
                family,
                callsite,
                counters);
            const auto end = __rdtsc();
            --threadAttribution.traversalDepth;
            if (family == ShadowTraversalFamily::directional &&
                scope.collectorCalls != 0 &&
                threadAttribution.directionalSampleCount <
                    threadAttribution.directionalSamples.size()) {
                auto& sample = threadAttribution.directionalSamples[
                    threadAttribution.directionalSampleCount++];
                sample.callsite = scope.directionalCallsite;
                sample.identityCount = scope.identityCount;
                sample.identityDrops = scope.identityDrops;
                sample.eventCount = scope.eventCount;
                sample.virtualEventCount = scope.virtualEventCount;
                sample.preambleEventCount = scope.preambleEventCount;
                sample.eventHashA = scope.eventHashA;
                sample.eventHashB = scope.eventHashB;
                sample.eventTokenSetHashA = scope.eventTokenSetHashA;
                sample.eventTokenSetHashB = scope.eventTokenSetHashB;
                sample.eventObjectSetHashA = scope.eventObjectSetHashA;
                sample.eventObjectSetHashB = scope.eventObjectSetHashB;
                std::copy_n(
                    scope.identities.begin(),
                    scope.identityCount,
                    sample.identities.begin());
            }
            if (counters) {
                const auto ticks = end - scope.startTicks;
                const auto bin = traversalBin(scope.collectorCalls);
                const auto familyIndex = static_cast<std::size_t>(family);
                counters->traversalCalls.fetch_add(1, std::memory_order_relaxed);
                counters->traversalTicks.fetch_add(
                    ticks,
                    std::memory_order_relaxed);
                counters->traversalBinCalls[bin].fetch_add(
                    1,
                    std::memory_order_relaxed);
                counters->traversalBinTicks[bin].fetch_add(
                    ticks,
                    std::memory_order_relaxed);
                counters->traversalBinCollectors[bin].fetch_add(
                    scope.collectorCalls,
                    std::memory_order_relaxed);
                counters->traversalBinPasses[bin].fetch_add(
                    scope.passRecords,
                    std::memory_order_relaxed);
                counters->traversalFamilyCalls[familyIndex].fetch_add(
                    1,
                    std::memory_order_relaxed);
                counters->traversalFamilyTicks[familyIndex].fetch_add(
                    ticks,
                    std::memory_order_relaxed);
                counters->traversalFamilyCollectors[familyIndex].fetch_add(
                    scope.collectorCalls,
                    std::memory_order_relaxed);
                counters->traversalFamilyPasses[familyIndex].fetch_add(
                    scope.passRecords,
                    std::memory_order_relaxed);
                if (scope.directionalCallsite != SIZE_MAX) {
                    counters->directionalCallsiteCalls[
                        scope.directionalCallsite].fetch_add(
                        1,
                        std::memory_order_relaxed);
                    counters->directionalCallsiteCollectors[
                        scope.directionalCallsite].fetch_add(
                        scope.collectorCalls,
                        std::memory_order_relaxed);
                    counters->directionalCallsitePasses[
                        scope.directionalCallsite].fetch_add(
                        scope.passRecords,
                        std::memory_order_relaxed);
                    counters->directionalCallsiteTicks[
                        scope.directionalCallsite].fetch_add(
                        ticks,
                        std::memory_order_relaxed);
                    counters->directionalCallsiteVirtualTicks[
                        scope.directionalCallsite].fetch_add(
                        scope.virtualCallbackTicks,
                        std::memory_order_relaxed);
                    counters->directionalCallsitePreambleTicks[
                        scope.directionalCallsite].fetch_add(
                        scope.preambleCallbackTicks,
                        std::memory_order_relaxed);
                    counters->directionalCallsiteVirtualEvents[
                        scope.directionalCallsite].fetch_add(
                        scope.virtualEventCount,
                        std::memory_order_relaxed);
                    counters->directionalCallsitePreambleEvents[
                        scope.directionalCallsite].fetch_add(
                        scope.preambleEventCount,
                        std::memory_order_relaxed);
                    counters->directionalCallsiteAcceptedEvents[
                        scope.directionalCallsite].fetch_add(
                        scope.acceptedVirtualEvents,
                        std::memory_order_relaxed);
                    counters->directionalCallsiteRejectedEvents[
                        scope.directionalCallsite].fetch_add(
                        scope.rejectedVirtualEvents,
                        std::memory_order_relaxed);
                }
                updateMaximum(counters->maximumTraversalTicks, ticks);
                updateMaximum(
                    counters->maximumTraversalCollectors,
                    scope.collectorCalls);
                updateMaximum(
                    counters->maximumTraversalPasses,
                    scope.passRecords);
            }
        }

        void __fastcall hookCaptureBegin(
            const std::uintptr_t accumulator) noexcept
        {
            if (!originalCaptureBegin) {
                return;
            }
            originalCaptureBegin(accumulator);
            threadAttribution.captureStartTicks =
                enabled() ? __rdtsc() : 0;
        }

        void __fastcall hookDispatch() noexcept
        {
            if (!originalDispatch) {
                return;
            }
            if (!enabled()) {
                threadAttribution.captureStartTicks = 0;
                originalDispatch();
                return;
            }
            auto* counters = shard();
            const auto dispatchStart = __rdtsc();
            const auto captureStart = threadAttribution.captureStartTicks;
            threadAttribution.captureStartTicks = 0;
            if (counters && captureStart != 0) {
                counters->serialCaptureCalls.fetch_add(
                    1,
                    std::memory_order_relaxed);
                counters->serialCaptureTicks.fetch_add(
                    dispatchStart - captureStart,
                    std::memory_order_relaxed);
            }
            originalDispatch();
            if (counters) {
                counters->dispatchCalls.fetch_add(1, std::memory_order_relaxed);
                counters->dispatchTicks.fetch_add(
                    __rdtsc() - dispatchStart,
                    std::memory_order_relaxed);
            }
        }

        void __fastcall hookWorker(const std::uintptr_t context) noexcept
        {
            if (!originalWorker) {
                return;
            }
            if (!enabled()) {
                originalWorker(context);
                return;
            }
            auto* counters = shard();
            const auto start = __rdtsc();
            originalWorker(context);
            if (counters) {
                counters->workerCalls.fetch_add(1, std::memory_order_relaxed);
                counters->workerTicks.fetch_add(
                    __rdtsc() - start,
                    std::memory_order_relaxed);
            }
        }

        void __fastcall hookMerge() noexcept
        {
            if (!originalMerge) {
                return;
            }
            if (!enabled()) {
                originalMerge();
                return;
            }
            auto* counters = shard();
            const auto start = __rdtsc();
            originalMerge();
            if (counters) {
                counters->mergeCalls.fetch_add(1, std::memory_order_relaxed);
                counters->mergeTicks.fetch_add(
                    __rdtsc() - start,
                    std::memory_order_relaxed);
            }
        }

        void __fastcall hookDynamicKickoff(
            const std::uintptr_t accumulator) noexcept
        {
            if (!originalDynamicKickoff) {
                return;
            }
            originalDynamicKickoff(accumulator);
            if (!enabled()) {
                threadAttribution.dynamicStartTicks = 0;
                return;
            }
            threadAttribution.dynamicStartTicks = __rdtsc();
            if (auto* counters = shard()) {
                counters->dynamicKickoffs.fetch_add(
                    1,
                    std::memory_order_relaxed);
            }
        }

        void __fastcall hookDynamicWorker(const std::uintptr_t ordinal) noexcept
        {
            if (!originalDynamicWorker) {
                return;
            }
            if (!enabled()) {
                originalDynamicWorker(ordinal);
                return;
            }
            auto* counters = shard();
            const auto start = __rdtsc();
            originalDynamicWorker(ordinal);
            if (counters) {
                const auto ticks = __rdtsc() - start;
                counters->dynamicWorkerCalls.fetch_add(
                    1,
                    std::memory_order_relaxed);
                counters->dynamicWorkerTicks.fetch_add(
                    ticks,
                    std::memory_order_relaxed);
                if (ordinal < kDynamicShadowWorkerLaneCount) {
                    counters->dynamicWorkerLaneCalls[ordinal].fetch_add(
                        1,
                        std::memory_order_relaxed);
                    counters->dynamicWorkerLaneTicks[ordinal].fetch_add(
                        ticks,
                        std::memory_order_relaxed);
                }
            }
        }

        void __fastcall hookDynamicJoin() noexcept
        {
            if (!originalDynamicJoin) {
                return;
            }
            if (!enabled()) {
                threadAttribution.dynamicStartTicks = 0;
                originalDynamicJoin();
                return;
            }
            auto* counters = shard();
            const auto joinStart = __rdtsc();
            originalDynamicJoin();
            const auto end = __rdtsc();
            const auto dynamicStart = threadAttribution.dynamicStartTicks;
            threadAttribution.dynamicStartTicks = 0;
            if (counters) {
                counters->dynamicJoins.fetch_add(1, std::memory_order_relaxed);
                counters->dynamicJoinTicks.fetch_add(
                    end - joinStart,
                    std::memory_order_relaxed);
                if (dynamicStart != 0) {
                    counters->dynamicLatencyTicks.fetch_add(
                        end - dynamicStart,
                        std::memory_order_relaxed);
                }
            }
        }

        template <typename Member>
        [[nodiscard]] std::uint64_t sum(Member member) noexcept
        {
            std::uint64_t total{};
            for (const auto& counters : counterShards) {
                total += (counters.*member).load(std::memory_order_relaxed);
            }
            return total;
        }

        template <std::size_t Size, typename Member>
        [[nodiscard]] std::array<std::uint64_t, Size> sumArray(
            Member member) noexcept
        {
            std::array<std::uint64_t, Size> totals{};
            for (const auto& counters : counterShards) {
                for (std::size_t index = 0; index < Size; ++index) {
                    totals[index] += (counters.*member)[index].load(
                        std::memory_order_relaxed);
                }
            }
            return totals;
        }

        template <typename Member>
        [[nodiscard]] std::uint64_t maximum(Member member) noexcept
        {
            std::uint64_t result{};
            for (const auto& counters : counterShards) {
                result = (std::max)(
                    result,
                    (counters.*member).load(std::memory_order_relaxed));
            }
            return result;
        }
    }

    bool installShadowPhase0ProfilerHooks() noexcept
    {
        if (hooksInstalled.load(std::memory_order_acquire)) {
            return true;
        }
        const auto module = reinterpret_cast<std::uintptr_t>(
            GetModuleHandleW(nullptr));
        if (!module || module > UINTPTR_MAX - kFrameCoordinatorRva ||
            module > UINTPTR_MAX - kCasterCollectorRva ||
            module > UINTPTR_MAX - kPassAppendRva) {
            return false;
        }
        profilerModuleBase = module;
        const std::array<void*, 3> targets{
            reinterpret_cast<void*>(module + kFrameCoordinatorRva),
            reinterpret_cast<void*>(module + kCasterCollectorRva),
            reinterpret_cast<void*>(module + kPassAppendRva),
        };
        const std::array entryMatches{
            verifyEntry(
                "frame-coordinator",
                kFrameCoordinatorRva,
                targets[0],
                kFrameCoordinatorEntry),
            verifyEntry(
                "caster-collector",
                kCasterCollectorRva,
                targets[1],
                kCasterCollectorEntry),
            verifyEntry(
                "pass-append",
                kPassAppendRva,
                targets[2],
                kPassAppendEntry),
        };
        if (std::any_of(
                entryMatches.begin(),
                entryMatches.end(),
                [](const bool matches) noexcept { return !matches; })) {
            logging::critical(
                "Shadow profiler native identity gate failed; all profiler hooks remain disabled.");
            return false;
        }
        const std::array<void*, 3> detours{
            reinterpret_cast<void*>(&hookFrameCoordinator),
            reinterpret_cast<void*>(&hookCasterCollector),
            reinterpret_cast<void*>(&hookPassAppend),
        };
        std::array<void*, 3> trampolines{};
        std::size_t created{};
        for (; created < targets.size(); ++created) {
            const auto status = MH_CreateHook(
                targets[created], detours[created], &trampolines[created]);
            if (status != MH_OK || !executableRange(trampolines[created], 1)) {
                if (status == MH_OK) {
                    ++created;
                }
                break;
            }
        }
        if (created != targets.size()) {
            for (std::size_t index = 0; index < created; ++index) {
                (void)MH_RemoveHook(targets[index]);
            }
            logging::critical(
                "Shadow profiler hook creation failed; all profiler hooks remain disabled.");
            return false;
        }
        originalFrameCoordinator = reinterpret_cast<FrameCoordinatorFunction>(
            trampolines[0]);
        originalCasterCollector = reinterpret_cast<CasterCollectorFunction>(
            trampolines[1]);
        originalPassAppend = reinterpret_cast<PassAppendFunction>(
            trampolines[2]);
        for (auto* target : targets) {
            if (MH_QueueEnableHook(target) != MH_OK) {
                for (auto* rollback : targets) {
                    (void)MH_RemoveHook(rollback);
                }
                originalFrameCoordinator = nullptr;
                originalCasterCollector = nullptr;
                originalPassAppend = nullptr;
                return false;
            }
        }
        if (MH_ApplyQueued() != MH_OK) {
            for (auto* target : targets) {
                (void)MH_RemoveHook(target);
            }
            originalFrameCoordinator = nullptr;
            originalCasterCollector = nullptr;
            originalPassAppend = nullptr;
            return false;
        }
        hooksInstalled.store(true, std::memory_order_release);
        logging::info(
            "Installed exact Fallout4VR shadow frame, caster, and pass profiler boundaries; level 0 remains pass-through.");

        const std::array<void*, 8> stageTargets{
            reinterpret_cast<void*>(module + kTraversalRva),
            reinterpret_cast<void*>(module + kCaptureBeginRva),
            reinterpret_cast<void*>(module + kDispatchRva),
            reinterpret_cast<void*>(module + kWorkerRva),
            reinterpret_cast<void*>(module + kMergeRva),
            reinterpret_cast<void*>(module + kDynamicKickoffRva),
            reinterpret_cast<void*>(module + kDynamicWorkerRva),
            reinterpret_cast<void*>(module + kDynamicJoinRva),
        };
        const std::array stageMatches{
            verifyEntry(
                "scene-traversal",
                kTraversalRva,
                stageTargets[0],
                kTraversalEntry),
            verifyEntry(
                "capture-begin",
                kCaptureBeginRva,
                stageTargets[1],
                kCaptureBeginEntry),
            verifyEntry(
                "dispatch-wait-merge",
                kDispatchRva,
                stageTargets[2],
                kDispatchEntry),
            verifyEntry(
                "accepted-job-worker",
                kWorkerRva,
                stageTargets[3],
                kWorkerEntry),
            verifyEntry(
                "serial-merge",
                kMergeRva,
                stageTargets[4],
                kMergeEntry),
            verifyEntry(
                "dynamic-kickoff",
                kDynamicKickoffRva,
                stageTargets[5],
                kDynamicKickoffEntry),
            verifyEntry(
                "dynamic-worker",
                kDynamicWorkerRva,
                stageTargets[6],
                kDynamicWorkerEntry),
            verifyEntry(
                "dynamic-join",
                kDynamicJoinRva,
                stageTargets[7],
                kDynamicJoinEntry),
        };
        if (std::any_of(
                stageMatches.begin(),
                stageMatches.end(),
                [](const bool matches) noexcept { return !matches; })) {
            logging::warn(
                "Detailed shadow-stage profiler identity gate failed; broad frame/caster/pass profiling remains active.");
            return true;
        }
        const std::array<void*, 8> stageDetours{
            reinterpret_cast<void*>(&hookTraversal),
            reinterpret_cast<void*>(&hookCaptureBegin),
            reinterpret_cast<void*>(&hookDispatch),
            reinterpret_cast<void*>(&hookWorker),
            reinterpret_cast<void*>(&hookMerge),
            reinterpret_cast<void*>(&hookDynamicKickoff),
            reinterpret_cast<void*>(&hookDynamicWorker),
            reinterpret_cast<void*>(&hookDynamicJoin),
        };
        std::array<void*, 8> stageTrampolines{};
        std::size_t stageCreated{};
        for (; stageCreated < stageTargets.size(); ++stageCreated) {
            const auto status = MH_CreateHook(
                stageTargets[stageCreated],
                stageDetours[stageCreated],
                &stageTrampolines[stageCreated]);
            if (status != MH_OK ||
                !executableRange(stageTrampolines[stageCreated], 1)) {
                if (status == MH_OK) {
                    ++stageCreated;
                }
                break;
            }
        }
        if (stageCreated != stageTargets.size()) {
            for (std::size_t index = 0; index < stageCreated; ++index) {
                (void)MH_RemoveHook(stageTargets[index]);
            }
            logging::warn(
                "Detailed shadow-stage hook creation failed; broad frame/caster/pass profiling remains active.");
            return true;
        }
        originalTraversal = reinterpret_cast<TraversalFunction>(
            stageTrampolines[0]);
        originalCaptureBegin = reinterpret_cast<UnaryFunction>(
            stageTrampolines[1]);
        originalDispatch = reinterpret_cast<NullaryFunction>(
            stageTrampolines[2]);
        originalWorker = reinterpret_cast<UnaryFunction>(
            stageTrampolines[3]);
        originalMerge = reinterpret_cast<NullaryFunction>(
            stageTrampolines[4]);
        originalDynamicKickoff = reinterpret_cast<UnaryFunction>(
            stageTrampolines[5]);
        originalDynamicWorker = reinterpret_cast<UnaryFunction>(
            stageTrampolines[6]);
        originalDynamicJoin = reinterpret_cast<NullaryFunction>(
            stageTrampolines[7]);
        for (auto* target : stageTargets) {
            if (MH_QueueEnableHook(target) != MH_OK) {
                for (auto* rollback : stageTargets) {
                    (void)MH_RemoveHook(rollback);
                }
                logging::warn(
                    "Detailed shadow-stage hook activation failed; broad frame/caster/pass profiling remains active.");
                return true;
            }
        }
        if (MH_ApplyQueued() != MH_OK) {
            for (auto* target : stageTargets) {
                (void)MH_RemoveHook(target);
            }
            logging::warn(
                "Detailed shadow-stage hook activation failed; broad frame/caster/pass profiling remains active.");
            return true;
        }
        stageHooksInstalled.store(true, std::memory_order_release);
        logging::info(
            "Installed exact Fallout4VR serial traversal, accumulation worker, merge, and dynamic-caster stage profiler boundaries.");

        const std::array<void*, 2> eventTargets{
            reinterpret_cast<void*>(module + kAccumulatorVirtualRva),
            reinterpret_cast<void*>(module + kAccumulatorPreambleRva),
        };
        const std::array eventMatches{
            verifyEntry(
                "accumulator-virtual",
                kAccumulatorVirtualRva,
                eventTargets[0],
                kAccumulatorVirtualEntry),
            verifyEntry(
                "accumulator-preamble",
                kAccumulatorPreambleRva,
                eventTargets[1],
                kAccumulatorPreambleEntry),
        };
        const auto scopedAccumulationDependenciesMatch =
            verifyEntry(
                "accumulation-enabled-getter",
                kAccumulationEnabledGetterRva,
                reinterpret_cast<void*>(
                    module + kAccumulationEnabledGetterRva),
                kAccumulationEnabledGetterEntry) &&
            accessibleRange(
                reinterpret_cast<const void*>(
                    module + kAccumulationEnabledFlagRva),
                sizeof(std::uint8_t),
                true);
        const auto replayDependenciesMatch =
            scopedAccumulationDependenciesMatch &&
            verifyEntry(
                "accumulation-guard",
                kAccumulationGuardRva,
                reinterpret_cast<void*>(module + kAccumulationGuardRva),
                kAccumulationGuardEntry) &&
            accessibleRange(
                reinterpret_cast<const void*>(module + kTlsIndexRva),
                sizeof(DWORD),
                false);
        if (std::any_of(
                eventMatches.begin(),
                eventMatches.end(),
                [](const bool matches) noexcept { return !matches; })) {
            logging::warn(
                "Directional accumulator-event profiler identity gate failed; traversal and stage profiling remain active.");
            return true;
        }
        const std::array<void*, 2> eventDetours{
            reinterpret_cast<void*>(&hookAccumulatorVirtual),
            reinterpret_cast<void*>(&hookAccumulatorPreamble),
        };
        std::array<void*, 2> eventTrampolines{};
        std::size_t eventCreated{};
        for (; eventCreated < eventTargets.size(); ++eventCreated) {
            const auto status = MH_CreateHook(
                eventTargets[eventCreated],
                eventDetours[eventCreated],
                &eventTrampolines[eventCreated]);
            if (status != MH_OK ||
                !executableRange(eventTrampolines[eventCreated], 1)) {
                if (status == MH_OK) {
                    ++eventCreated;
                }
                break;
            }
        }
        if (eventCreated != eventTargets.size()) {
            for (std::size_t index = 0; index < eventCreated; ++index) {
                (void)MH_RemoveHook(eventTargets[index]);
            }
            logging::warn(
                "Directional accumulator-event hook creation failed; traversal and stage profiling remain active.");
            return true;
        }
        originalAccumulatorVirtual =
            reinterpret_cast<AccumulatorVirtualFunction>(
                eventTrampolines[0]);
        originalAccumulatorPreamble =
            reinterpret_cast<AccumulatorPreambleFunction>(
                eventTrampolines[1]);
        for (auto* target : eventTargets) {
            if (MH_QueueEnableHook(target) != MH_OK) {
                for (auto* rollback : eventTargets) {
                    (void)MH_RemoveHook(rollback);
                }
                logging::warn(
                    "Directional accumulator-event hook activation failed; traversal and stage profiling remain active.");
                return true;
            }
        }
        if (MH_ApplyQueued() != MH_OK) {
            for (auto* target : eventTargets) {
                (void)MH_RemoveHook(target);
            }
            logging::warn(
                "Directional accumulator-event hook activation failed; traversal and stage profiling remain active.");
            return true;
        }
        eventHooksInstalled.store(true, std::memory_order_release);
        if (scopedAccumulationDependenciesMatch) {
            accumulationEnabledGetter =
                reinterpret_cast<BooleanGetterFunction>(
                    module + kAccumulationEnabledGetterRva);
            accumulationEnabledFlag = reinterpret_cast<std::uint8_t*>(
                module + kAccumulationEnabledFlagRva);
            logging::info(
                "Scoped directional accumulation dependencies passed their exact runtime identity gate.");
        } else {
            logging::warn(
                "Scoped directional accumulation dependencies failed their runtime identity gate; the experiment remains stock-pass-through.");
        }
        if (replayDependenciesMatch) {
            accumulationGuard = reinterpret_cast<BooleanSetterFunction>(
                module + kAccumulationGuardRva);
            tlsIndex = reinterpret_cast<const DWORD*>(module + kTlsIndexRva);
            logging::info(
                "Directional shared-cascade replay dependencies passed their exact runtime identity gate.");
        } else {
            logging::warn(
                "Directional shared-cascade replay dependencies failed their runtime identity gate; the experiment remains stock-pass-through.");
        }
        logging::info(
            "Installed exact directional accumulator virtual and preamble event profiler boundaries.");
        return true;
    }

    void setShadowProfilerLevel(const std::uint32_t level) noexcept
    {
        profilerLevel.store(level == 0 ? 0U : 1U, std::memory_order_release);
    }

    void setScopedDirectionalAccumulationEnabled(const bool enabled) noexcept
    {
        scopedDirectionalAccumulationEnabled.store(
            enabled,
            std::memory_order_release);
    }

    void setSharedCascadeReplayEnabled(const bool enabled) noexcept
    {
        sharedCascadeReplayEnabled.store(enabled, std::memory_order_release);
    }

    void observeShadowQueue() noexcept
    {
        if (!enabled()) {
            return;
        }
        if (auto* counters = shard()) {
            counters->queueCalls.fetch_add(1, std::memory_order_relaxed);
        }
    }

    void beginShadowTaskExecution() noexcept
    {
        if (!enabled()) {
            return;
        }
        const auto depth = threadAttribution.depth;
        push(AttributionKind::task);
        if (depth < kAttributionCapacity) {
            threadAttribution.taskStartTicks[depth] = __rdtsc();
        }
    }

    void endShadowTaskExecution() noexcept
    {
        if (threadAttribution.taskDepth == 0) {
            return;
        }
        const auto depth = threadAttribution.depth;
        const auto start = depth != 0 ?
            threadAttribution.taskStartTicks[depth - 1] : 0;
        pop(AttributionKind::task);
        if (auto* counters = shard()) {
            counters->taskExecutions.fetch_add(1, std::memory_order_relaxed);
            if (start != 0) {
                counters->taskTicks.fetch_add(
                    __rdtsc() - start,
                    std::memory_order_relaxed);
            }
        }
    }

    void observeShadowDraw(
        const ShadowDrawKind kind,
        const std::uint32_t elementCount,
        const std::uint32_t instanceCount) noexcept
    {
        if (!enabled() || threadAttribution.taskDepth == 0) {
            return;
        }
        auto* counters = shard();
        if (!counters) {
            return;
        }
        switch (kind) {
        case ShadowDrawKind::indexed:
            counters->drawIndexedCalls.fetch_add(1, std::memory_order_relaxed);
            break;
        case ShadowDrawKind::vertices:
            counters->drawCalls.fetch_add(1, std::memory_order_relaxed);
            break;
        case ShadowDrawKind::indexedInstanced:
            counters->drawIndexedInstancedCalls.fetch_add(
                1,
                std::memory_order_relaxed);
            break;
        case ShadowDrawKind::instanced:
            counters->drawInstancedCalls.fetch_add(1, std::memory_order_relaxed);
            break;
        }
        counters->drawElements.fetch_add(
            static_cast<std::uint64_t>(elementCount) * instanceCount,
            std::memory_order_relaxed);
        counters->drawInstances.fetch_add(
            instanceCount,
            std::memory_order_relaxed);
    }

    ShadowPhase0Snapshot shadowPhase0Snapshot() noexcept
    {
        return {
            .hooksInstalled = hooksInstalled.load(std::memory_order_acquire),
            .stageHooksInstalled =
                stageHooksInstalled.load(std::memory_order_acquire),
            .eventHooksInstalled =
                eventHooksInstalled.load(std::memory_order_acquire),
            .level = profilerLevel.load(std::memory_order_acquire),
            .frameCalls = sum(&CounterShard::frameCalls),
            .frameTicks = sum(&CounterShard::frameTicks),
            .collectorCalls = sum(&CounterShard::collectorCalls),
            .collectorTicks = sum(&CounterShard::collectorTicks),
            .passRecords = sum(&CounterShard::passRecords),
            .queueCalls = sum(&CounterShard::queueCalls),
            .taskExecutions = sum(&CounterShard::taskExecutions),
            .taskTicks = sum(&CounterShard::taskTicks),
            .drawIndexedCalls = sum(&CounterShard::drawIndexedCalls),
            .drawCalls = sum(&CounterShard::drawCalls),
            .drawIndexedInstancedCalls =
                sum(&CounterShard::drawIndexedInstancedCalls),
            .drawInstancedCalls = sum(&CounterShard::drawInstancedCalls),
            .drawElements = sum(&CounterShard::drawElements),
            .drawInstances = sum(&CounterShard::drawInstances),
            .attributionOverflows = sum(&CounterShard::attributionOverflows),
            .droppedThreads = droppedThreads.load(std::memory_order_relaxed),
            .traversalCalls = sum(&CounterShard::traversalCalls),
            .traversalTicks = sum(&CounterShard::traversalTicks),
            .serialCaptureCalls = sum(&CounterShard::serialCaptureCalls),
            .serialCaptureTicks = sum(&CounterShard::serialCaptureTicks),
            .dispatchCalls = sum(&CounterShard::dispatchCalls),
            .dispatchTicks = sum(&CounterShard::dispatchTicks),
            .workerCalls = sum(&CounterShard::workerCalls),
            .workerTicks = sum(&CounterShard::workerTicks),
            .mergeCalls = sum(&CounterShard::mergeCalls),
            .mergeTicks = sum(&CounterShard::mergeTicks),
            .dynamicKickoffs = sum(&CounterShard::dynamicKickoffs),
            .dynamicWorkerCalls = sum(&CounterShard::dynamicWorkerCalls),
            .dynamicWorkerTicks = sum(&CounterShard::dynamicWorkerTicks),
            .dynamicWorkerLaneCalls = sumArray<
                kDynamicShadowWorkerLaneCount>(
                &CounterShard::dynamicWorkerLaneCalls),
            .dynamicWorkerLaneTicks = sumArray<
                kDynamicShadowWorkerLaneCount>(
                &CounterShard::dynamicWorkerLaneTicks),
            .dynamicJoins = sum(&CounterShard::dynamicJoins),
            .dynamicLatencyTicks = sum(&CounterShard::dynamicLatencyTicks),
            .dynamicJoinTicks = sum(&CounterShard::dynamicJoinTicks),
            .traversalBinCalls = sumArray<
                kShadowTraversalHistogramBinCount>(
                &CounterShard::traversalBinCalls),
            .traversalBinTicks = sumArray<
                kShadowTraversalHistogramBinCount>(
                &CounterShard::traversalBinTicks),
            .traversalBinCollectors = sumArray<
                kShadowTraversalHistogramBinCount>(
                &CounterShard::traversalBinCollectors),
            .traversalBinPasses = sumArray<
                kShadowTraversalHistogramBinCount>(
                &CounterShard::traversalBinPasses),
            .traversalFamilyCalls = sumArray<kShadowTraversalFamilyCount>(
                &CounterShard::traversalFamilyCalls),
            .traversalFamilyTicks = sumArray<kShadowTraversalFamilyCount>(
                &CounterShard::traversalFamilyTicks),
            .traversalFamilyCollectors = sumArray<
                kShadowTraversalFamilyCount>(
                &CounterShard::traversalFamilyCollectors),
            .traversalFamilyPasses = sumArray<kShadowTraversalFamilyCount>(
                &CounterShard::traversalFamilyPasses),
            .maximumTraversalTicks = maximum(
                &CounterShard::maximumTraversalTicks),
            .maximumTraversalCollectors = maximum(
                &CounterShard::maximumTraversalCollectors),
            .maximumTraversalPasses = maximum(
                &CounterShard::maximumTraversalPasses),
            .directionalCallsiteCalls = sumArray<
                kDirectionalTraversalCallsiteCount>(
                &CounterShard::directionalCallsiteCalls),
            .directionalCallsiteCollectors = sumArray<
                kDirectionalTraversalCallsiteCount>(
                &CounterShard::directionalCallsiteCollectors),
            .directionalCallsitePasses = sumArray<
                kDirectionalTraversalCallsiteCount>(
                &CounterShard::directionalCallsitePasses),
            .directionalCallsiteTicks = sumArray<
                kDirectionalTraversalCallsiteCount>(
                &CounterShard::directionalCallsiteTicks),
            .directionalCallsiteVirtualTicks = sumArray<
                kDirectionalTraversalCallsiteCount>(
                &CounterShard::directionalCallsiteVirtualTicks),
            .directionalCallsitePreambleTicks = sumArray<
                kDirectionalTraversalCallsiteCount>(
                &CounterShard::directionalCallsitePreambleTicks),
            .directionalCallsiteVirtualEvents = sumArray<
                kDirectionalTraversalCallsiteCount>(
                &CounterShard::directionalCallsiteVirtualEvents),
            .directionalCallsitePreambleEvents = sumArray<
                kDirectionalTraversalCallsiteCount>(
                &CounterShard::directionalCallsitePreambleEvents),
            .directionalCallsiteAcceptedEvents = sumArray<
                kDirectionalTraversalCallsiteCount>(
                &CounterShard::directionalCallsiteAcceptedEvents),
            .directionalCallsiteRejectedEvents = sumArray<
                kDirectionalTraversalCallsiteCount>(
                &CounterShard::directionalCallsiteRejectedEvents),
            .directionalPairFrames = sum(
                &CounterShard::directionalPairFrames),
            .directionalMatchedEntries = sum(
                &CounterShard::directionalMatchedEntries),
            .directionalMinimumEntries = sum(
                &CounterShard::directionalMinimumEntries),
            .directionalExactSetFrames = sum(
                &CounterShard::directionalExactSetFrames),
            .directionalExactOrderFrames = sum(
                &CounterShard::directionalExactOrderFrames),
            .directionalIdentityDrops = sum(
                &CounterShard::directionalIdentityDrops),
            .directionalExtraSamples = sum(
                &CounterShard::directionalExtraSamples),
            .directionalEventPairFrames = sum(
                &CounterShard::directionalEventPairFrames),
            .directionalExactEventFrames = sum(
                &CounterShard::directionalExactEventFrames),
            .directionalExactTokenSetFrames = sum(
                &CounterShard::directionalExactTokenSetFrames),
            .directionalExactObjectSetFrames = sum(
                &CounterShard::directionalExactObjectSetFrames),
            .directionalFirstEvents = sum(
                &CounterShard::directionalFirstEvents),
            .directionalSecondEvents = sum(
                &CounterShard::directionalSecondEvents),
            .directionalPreambleEvents = sum(
                &CounterShard::directionalPreambleEvents),
            .directionalVirtualEvents = sum(
                &CounterShard::directionalVirtualEvents),
            .directionalEventDrops = sum(
                &CounterShard::directionalEventDrops),
            .scopedDirectionalAccumulationEnabled =
                scopedDirectionalAccumulationEnabled.load(
                    std::memory_order_acquire),
            .scopedDirectionalActivations = sum(
                &CounterShard::scopedDirectionalActivations),
            .scopedDirectionalRestores = sum(
                &CounterShard::scopedDirectionalRestores),
            .scopedDirectionalFallbacks = sum(
                &CounterShard::scopedDirectionalFallbacks),
            .sharedCascadeReplayEnabled =
                sharedCascadeReplayEnabled.load(std::memory_order_acquire),
            .sharedCascadeCaptures = sum(
                &CounterShard::sharedCascadeCaptures),
            .sharedCascadeReplays = sum(
                &CounterShard::sharedCascadeReplays),
            .sharedCascadeFallbacks = sum(
                &CounterShard::sharedCascadeFallbacks),
            .sharedCascadeOverflows = sum(
                &CounterShard::sharedCascadeOverflows),
        };
    }
}

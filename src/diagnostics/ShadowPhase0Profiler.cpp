#include "PCH.h"

#include "diagnostics/ShadowPhase0Profiler.h"
#include "support/Logger.h"

#include <intrin.h>

#include <algorithm>
#include <array>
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
        constexpr std::size_t kShardCount = 64;
        constexpr std::uint8_t kAttributionCapacity = 8;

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
            std::atomic<std::uint64_t> dynamicJoins{};
            std::atomic<std::uint64_t> dynamicLatencyTicks{};
            std::atomic<std::uint64_t> dynamicJoinTicks{};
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

        std::array<CounterShard, kShardCount> counterShards{};
        thread_local ThreadAttribution threadAttribution{};
        std::atomic<std::uint32_t> profilerLevel{};
        std::atomic_bool hooksInstalled{};
        std::atomic_bool stageHooksInstalled{};
        std::atomic<std::uint64_t> droppedThreads{};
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
            if (!enabled()) {
                originalFrameCoordinator(owner);
                return;
            }
            auto* counters = shard();
            const auto start = __rdtsc();
            push(AttributionKind::frame);
            originalFrameCoordinator(owner);
            pop(AttributionKind::frame);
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
                if (auto* counters = shard()) {
                    counters->passRecords.fetch_add(
                        1,
                        std::memory_order_relaxed);
                }
            }
            originalPassAppend(destination, pass, flags);
        }

        void __fastcall hookTraversal(
            const std::uintptr_t owner,
            const std::uintptr_t accumulator) noexcept
        {
            if (!originalTraversal) {
                return;
            }
            if (!enabled()) {
                originalTraversal(owner, accumulator);
                return;
            }
            auto* counters = shard();
            const auto start = __rdtsc();
            originalTraversal(owner, accumulator);
            if (counters) {
                counters->traversalCalls.fetch_add(1, std::memory_order_relaxed);
                counters->traversalTicks.fetch_add(
                    __rdtsc() - start,
                    std::memory_order_relaxed);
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
                counters->dynamicWorkerCalls.fetch_add(
                    1,
                    std::memory_order_relaxed);
                counters->dynamicWorkerTicks.fetch_add(
                    __rdtsc() - start,
                    std::memory_order_relaxed);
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
        return true;
    }

    void setShadowProfilerLevel(const std::uint32_t level) noexcept
    {
        profilerLevel.store(level == 0 ? 0U : 1U, std::memory_order_release);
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
            .dynamicJoins = sum(&CounterShard::dynamicJoins),
            .dynamicLatencyTicks = sum(&CounterShard::dynamicLatencyTicks),
            .dynamicJoinTicks = sum(&CounterShard::dynamicJoinTicks),
        };
    }
}

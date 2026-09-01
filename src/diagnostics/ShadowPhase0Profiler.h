#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace gpfix::diagnostics
{
    inline constexpr std::size_t kShadowTraversalHistogramBinCount = 9;
    inline constexpr std::size_t kShadowTraversalFamilyCount = 3;
    inline constexpr std::size_t kDirectionalTraversalCallsiteCount = 4;

    enum class ShadowDrawKind : std::uint8_t
    {
        indexed,
        vertices,
        indexedInstanced,
        instanced,
    };

    struct ShadowPhase0Snapshot final
    {
        bool hooksInstalled{};
        bool stageHooksInstalled{};
        bool eventHooksInstalled{};
        std::uint32_t level{};
        std::uint64_t frameCalls{};
        std::uint64_t frameTicks{};
        std::uint64_t collectorCalls{};
        std::uint64_t collectorTicks{};
        std::uint64_t passRecords{};
        std::uint64_t queueCalls{};
        std::uint64_t taskExecutions{};
        std::uint64_t taskTicks{};
        std::uint64_t drawIndexedCalls{};
        std::uint64_t drawCalls{};
        std::uint64_t drawIndexedInstancedCalls{};
        std::uint64_t drawInstancedCalls{};
        std::uint64_t drawElements{};
        std::uint64_t drawInstances{};
        std::uint64_t attributionOverflows{};
        std::uint64_t droppedThreads{};
        std::uint64_t traversalCalls{};
        std::uint64_t traversalTicks{};
        std::uint64_t serialCaptureCalls{};
        std::uint64_t serialCaptureTicks{};
        std::uint64_t dispatchCalls{};
        std::uint64_t dispatchTicks{};
        std::uint64_t workerCalls{};
        std::uint64_t workerTicks{};
        std::uint64_t mergeCalls{};
        std::uint64_t mergeTicks{};
        std::uint64_t dynamicKickoffs{};
        std::uint64_t dynamicWorkerCalls{};
        std::uint64_t dynamicWorkerTicks{};
        std::uint64_t dynamicJoins{};
        std::uint64_t dynamicLatencyTicks{};
        std::uint64_t dynamicJoinTicks{};
        std::array<std::uint64_t, kShadowTraversalHistogramBinCount>
            traversalBinCalls{};
        std::array<std::uint64_t, kShadowTraversalHistogramBinCount>
            traversalBinTicks{};
        std::array<std::uint64_t, kShadowTraversalHistogramBinCount>
            traversalBinCollectors{};
        std::array<std::uint64_t, kShadowTraversalHistogramBinCount>
            traversalBinPasses{};
        std::array<std::uint64_t, kShadowTraversalFamilyCount>
            traversalFamilyCalls{};
        std::array<std::uint64_t, kShadowTraversalFamilyCount>
            traversalFamilyTicks{};
        std::array<std::uint64_t, kShadowTraversalFamilyCount>
            traversalFamilyCollectors{};
        std::array<std::uint64_t, kShadowTraversalFamilyCount>
            traversalFamilyPasses{};
        std::uint64_t maximumTraversalTicks{};
        std::uint64_t maximumTraversalCollectors{};
        std::uint64_t maximumTraversalPasses{};
        std::array<std::uint64_t, kDirectionalTraversalCallsiteCount>
            directionalCallsiteCalls{};
        std::array<std::uint64_t, kDirectionalTraversalCallsiteCount>
            directionalCallsiteCollectors{};
        std::array<std::uint64_t, kDirectionalTraversalCallsiteCount>
            directionalCallsitePasses{};
        std::array<std::uint64_t, kDirectionalTraversalCallsiteCount>
            directionalCallsiteTicks{};
        std::array<std::uint64_t, kDirectionalTraversalCallsiteCount>
            directionalCallsiteVirtualTicks{};
        std::array<std::uint64_t, kDirectionalTraversalCallsiteCount>
            directionalCallsitePreambleTicks{};
        std::array<std::uint64_t, kDirectionalTraversalCallsiteCount>
            directionalCallsiteVirtualEvents{};
        std::array<std::uint64_t, kDirectionalTraversalCallsiteCount>
            directionalCallsitePreambleEvents{};
        std::array<std::uint64_t, kDirectionalTraversalCallsiteCount>
            directionalCallsiteAcceptedEvents{};
        std::array<std::uint64_t, kDirectionalTraversalCallsiteCount>
            directionalCallsiteRejectedEvents{};
        std::uint64_t directionalPairFrames{};
        std::uint64_t directionalMatchedEntries{};
        std::uint64_t directionalMinimumEntries{};
        std::uint64_t directionalExactSetFrames{};
        std::uint64_t directionalExactOrderFrames{};
        std::uint64_t directionalIdentityDrops{};
        std::uint64_t directionalExtraSamples{};
        std::uint64_t directionalEventPairFrames{};
        std::uint64_t directionalExactEventFrames{};
        std::uint64_t directionalExactTokenSetFrames{};
        std::uint64_t directionalExactObjectSetFrames{};
        std::uint64_t directionalFirstEvents{};
        std::uint64_t directionalSecondEvents{};
        std::uint64_t directionalPreambleEvents{};
        std::uint64_t directionalVirtualEvents{};
        std::uint64_t directionalEventDrops{};
    };

    // Hooks are installed only after the shared MinHook owner is active.
    // Level 0 is a fail-closed pass-through. Level 1 records aggregate CPU
    // work without retaining engine pointers or allocating in hot paths.
    [[nodiscard]] bool installShadowPhase0ProfilerHooks() noexcept;
    void setShadowProfilerLevel(std::uint32_t level) noexcept;

    void observeShadowQueue() noexcept;
    void beginShadowTaskExecution() noexcept;
    void endShadowTaskExecution() noexcept;
    void observeShadowDraw(
        ShadowDrawKind kind,
        std::uint32_t elementCount,
        std::uint32_t instanceCount) noexcept;

    [[nodiscard]] ShadowPhase0Snapshot shadowPhase0Snapshot() noexcept;
}

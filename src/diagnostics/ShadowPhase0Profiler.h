#pragma once

#include <cstdint>

namespace gpfix::diagnostics
{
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

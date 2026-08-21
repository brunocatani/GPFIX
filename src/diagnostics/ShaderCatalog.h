#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace gpfix::diagnostics
{
    enum class ShaderStage : std::uint8_t
    {
        vertex,
        pixel,
        compute,
    };

    enum class ShaderSemantic : std::uint8_t
    {
        unknown,
        sslrBlurH,
        sslrBlurV,
        sslrPrepass,
        sslrRaytracing,
        waterReflectionProducer,
    };

    struct ShaderIdentity
    {
        std::uint64_t hash{};
        std::uint64_t bytecodeSize{};
        std::array<std::uint32_t, 4> dxbcChecksum{};
        bool hasDxbcHeader{};
    };

    struct ResourceDescription
    {
        std::uint32_t slot{};
        std::uint32_t viewFormat{};
        std::uint32_t resourceFormat{};
        std::uint32_t viewDimension{};
        std::uint32_t width{};
        std::uint32_t height{};
        std::uint32_t arraySize{};
        std::uint32_t sampleCount{};
        bool present{};
    };

    struct ExecutionContract
    {
        static constexpr std::size_t kMaxShaderResources = 16;
        static constexpr std::size_t kMaxUnorderedAccessResources = 8;

        ResourceDescription colorTarget{};
        ResourceDescription depthTarget{};
        std::array<ResourceDescription, kMaxShaderResources>
            shaderResources{};
        std::array<ResourceDescription, kMaxUnorderedAccessResources>
            unorderedAccessResources{};
        float viewportX{};
        float viewportY{};
        float viewportWidth{};
        float viewportHeight{};
        std::uint32_t viewportCount{};
        std::uint32_t dispatchX{};
        std::uint32_t dispatchY{};
        std::uint32_t dispatchZ{};
        bool sideBySideViewport{};
    };

    struct ShaderRecord
    {
        ShaderIdentity identity{};
        ShaderStage stage{ ShaderStage::pixel };
        ExecutionContract contract{};
        std::atomic_uint64_t binds{};
        std::atomic_uint64_t executions{};
        std::atomic_uint8_t captureState{};
        std::atomic_uint8_t semanticProbeState{};
        std::atomic<ShaderSemantic> semantic{ ShaderSemantic::unknown };
        std::atomic_bool published{};
        std::atomic_bool contractReported{};
    };

    [[nodiscard]] ShaderIdentity identifyShader(
        const void* bytecode,
        std::size_t bytecodeLength) noexcept;

    class ShaderCatalog final
    {
    public:
        static constexpr std::size_t kMaxShaders = 4096;
        static constexpr std::size_t kLookupSlots = 8192;

        [[nodiscard]] ShaderRecord* registerShader(
            const void* shader,
            ShaderStage stage,
            const void* bytecode,
            std::size_t bytecodeLength) noexcept;
        [[nodiscard]] ShaderRecord* find(const void* shader) noexcept;
        [[nodiscard]] ShaderRecord* recordAt(std::size_t index) noexcept;
        [[nodiscard]] std::size_t publishedCount() const noexcept;
        [[nodiscard]] std::uint64_t droppedCount() const noexcept;

    private:
        struct LookupSlot
        {
            std::atomic_uintptr_t key{};
            std::atomic_uint32_t recordIndex{
                std::numeric_limits<std::uint32_t>::max()
            };
        };

        [[nodiscard]] static std::size_t lookupStart(
            std::uintptr_t key) noexcept;

        std::array<ShaderRecord, kMaxShaders> records_{};
        std::array<LookupSlot, kLookupSlots> lookup_{};
        std::atomic_size_t reservedCount_{};
        std::atomic_uint64_t droppedCount_{};
    };
}

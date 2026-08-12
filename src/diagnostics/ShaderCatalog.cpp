#include "diagnostics/ShaderCatalog.h"

#include <algorithm>
#include <cstring>

namespace gpfix::diagnostics
{
    namespace
    {
        constexpr std::uint64_t kFnvOffset = 14695981039346656037ull;
        constexpr std::uint64_t kFnvPrime = 1099511628211ull;
        constexpr std::uintptr_t kBusyKey = 1;

        [[nodiscard]] std::uint64_t fnv1a(
            const void* data,
            std::size_t size) noexcept
        {
            auto hash = kFnvOffset;
            const auto* bytes = static_cast<const std::uint8_t*>(data);
            for (std::size_t index = 0; index < size; ++index) {
                hash ^= bytes[index];
                hash *= kFnvPrime;
            }
            return hash;
        }
    }

    ShaderIdentity identifyShader(
        const void* bytecode,
        std::size_t bytecodeLength) noexcept
    {
        ShaderIdentity identity{
            .hash = bytecode && bytecodeLength ?
                fnv1a(bytecode, bytecodeLength) : 0,
            .bytecodeSize = bytecodeLength,
        };
        constexpr std::array<char, 4> signature{ 'D', 'X', 'B', 'C' };
        if (!bytecode || bytecodeLength < 20 ||
            std::memcmp(bytecode, signature.data(), signature.size()) != 0) {
            return identity;
        }
        std::memcpy(
            identity.dxbcChecksum.data(),
            static_cast<const std::byte*>(bytecode) + 4,
            16);
        identity.hasDxbcHeader = true;
        return identity;
    }

    std::size_t ShaderCatalog::lookupStart(std::uintptr_t key) noexcept
    {
        key ^= key >> 33;
        key *= 0xff51afd7ed558ccdull;
        key ^= key >> 33;
        return static_cast<std::size_t>(key) & (kLookupSlots - 1);
    }

    ShaderRecord* ShaderCatalog::registerShader(
        const void* shader,
        ShaderStage stage,
        const void* bytecode,
        std::size_t bytecodeLength) noexcept
    {
        const auto key = reinterpret_cast<std::uintptr_t>(shader);
        if (key <= kBusyKey) {
            return nullptr;
        }
        const auto index = reservedCount_.fetch_add(1, std::memory_order_relaxed);
        if (index >= kMaxShaders) {
            droppedCount_.fetch_add(1, std::memory_order_relaxed);
            return nullptr;
        }

        auto& record = records_[index];
        record.identity = identifyShader(bytecode, bytecodeLength);
        record.stage = stage;
        record.published.store(true, std::memory_order_release);

        const auto start = lookupStart(key);
        for (std::size_t probe = 0; probe < kLookupSlots; ++probe) {
            auto& slot = lookup_[(start + probe) & (kLookupSlots - 1)];
            auto observed = slot.key.load(std::memory_order_acquire);
            if (observed == key) {
                slot.recordIndex.store(
                    static_cast<std::uint32_t>(index),
                    std::memory_order_release);
                return &record;
            }
            if (observed != 0) {
                continue;
            }
            if (slot.key.compare_exchange_strong(
                    observed,
                    kBusyKey,
                    std::memory_order_acq_rel)) {
                slot.recordIndex.store(
                    static_cast<std::uint32_t>(index),
                    std::memory_order_relaxed);
                slot.key.store(key, std::memory_order_release);
                return &record;
            }
        }
        droppedCount_.fetch_add(1, std::memory_order_relaxed);
        return nullptr;
    }

    ShaderRecord* ShaderCatalog::find(const void* shader) noexcept
    {
        const auto key = reinterpret_cast<std::uintptr_t>(shader);
        if (key <= kBusyKey) {
            return nullptr;
        }
        const auto start = lookupStart(key);
        for (std::size_t probe = 0; probe < kLookupSlots; ++probe) {
            auto& slot = lookup_[(start + probe) & (kLookupSlots - 1)];
            const auto observed = slot.key.load(std::memory_order_acquire);
            if (observed == 0) {
                return nullptr;
            }
            if (observed != key) {
                continue;
            }
            const auto index = slot.recordIndex.load(std::memory_order_acquire);
            if (index >= kMaxShaders) {
                return nullptr;
            }
            auto& record = records_[index];
            return record.published.load(std::memory_order_acquire) ?
                &record : nullptr;
        }
        return nullptr;
    }

    ShaderRecord* ShaderCatalog::recordAt(std::size_t index) noexcept
    {
        if (index >= kMaxShaders) {
            return nullptr;
        }
        auto& record = records_[index];
        return record.published.load(std::memory_order_acquire) ?
            &record : nullptr;
    }

    std::size_t ShaderCatalog::publishedCount() const noexcept
    {
        return std::min(
            reservedCount_.load(std::memory_order_acquire),
            kMaxShaders);
    }

    std::uint64_t ShaderCatalog::droppedCount() const noexcept
    {
        return droppedCount_.load(std::memory_order_acquire);
    }
}

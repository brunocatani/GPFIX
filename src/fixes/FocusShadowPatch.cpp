#include "fixes/FocusShadowPatch.h"

#include "fixes/DxbcChecksum.h"

#include <array>
#include <cstdint>
#include <cstring>
#include <optional>

namespace gpfix::fixes
{
    namespace
    {
        // dcl_resource_texture2darray (float,float,float,float) t5
        constexpr std::array<std::uint32_t, 4> kStockShadowMapDeclaration{
            0x04004058u,
            0x00107000u,
            0x00000005u,
            0x00005555u,
        };

        // Resource operand shared by both stock sample_c_lz instructions.
        constexpr std::array<std::uint32_t, 2> kStockShadowMapSample{
            0x00107006u,
            0x00000005u,
        };

        constexpr std::size_t kDeclarationSlotWord = 2;
        constexpr std::size_t kSampleSlotWord = 1;
        constexpr std::uint32_t kAlternateShadowMapSlot = 4;
        constexpr std::size_t kExpectedSampleCount = 2;

        template <std::size_t SequenceSize>
        [[nodiscard]] std::optional<std::size_t> findUniqueSequence(
            std::span<const std::byte> bytecode,
            const std::array<std::uint32_t, SequenceSize>& sequence) noexcept
        {
            const auto sequenceSize = sequence.size() * sizeof(std::uint32_t);
            if (bytecode.size() < sequenceSize) {
                return std::nullopt;
            }
            std::optional<std::size_t> match;
            for (std::size_t offset = 0;
                 offset <= bytecode.size() - sequenceSize;
                 offset += sizeof(std::uint32_t)) {
                if (std::memcmp(
                        bytecode.data() + offset,
                        sequence.data(),
                        sequenceSize) != 0) {
                    continue;
                }
                if (match) {
                    return std::nullopt;
                }
                match = offset;
            }
            return match;
        }

        [[nodiscard]] std::optional<std::array<std::size_t, 2>>
            findSampleOperands(std::span<const std::byte> bytecode) noexcept
        {
            constexpr auto sequenceSize =
                kStockShadowMapSample.size() * sizeof(std::uint32_t);
            if (bytecode.size() < sequenceSize) {
                return std::nullopt;
            }
            std::array<std::size_t, kExpectedSampleCount> matches{};
            std::size_t matchCount{};
            for (std::size_t offset = 0;
                 offset <= bytecode.size() - sequenceSize;
                 offset += sizeof(std::uint32_t)) {
                if (std::memcmp(
                        bytecode.data() + offset,
                        kStockShadowMapSample.data(),
                        sequenceSize) != 0) {
                    continue;
                }
                if (matchCount == matches.size()) {
                    return std::nullopt;
                }
                matches[matchCount++] = offset;
            }
            if (matchCount != matches.size()) {
                return std::nullopt;
            }
            return matches;
        }

        [[nodiscard]] bool writeU32(
            std::span<std::byte> bytes,
            const std::size_t offset,
            const std::uint32_t value) noexcept
        {
            if (offset > bytes.size() ||
                sizeof(value) > bytes.size() - offset) {
                return false;
            }
            std::memcpy(bytes.data() + offset, &value, sizeof(value));
            return true;
        }
    }

    bool patchStockFocusShadowMapResource(
        const std::span<const std::byte> stockBytecode,
        std::vector<std::byte>& patchedBytecode) noexcept
    {
        patchedBytecode.clear();
        try {
            const auto declaration = findUniqueSequence(
                stockBytecode,
                kStockShadowMapDeclaration);
            const auto samples = findSampleOperands(stockBytecode);
            if (!declaration || !samples) {
                return false;
            }

            auto candidate = std::vector<std::byte>{
                stockBytecode.begin(),
                stockBytecode.end(),
            };
            if (!writeU32(
                    candidate,
                    *declaration +
                        kDeclarationSlotWord * sizeof(std::uint32_t),
                    kAlternateShadowMapSlot)) {
                return false;
            }
            for (const auto sample : *samples) {
                if (!writeU32(
                        candidate,
                        sample + kSampleSlotWord * sizeof(std::uint32_t),
                        kAlternateShadowMapSlot)) {
                    return false;
                }
            }
            if (!recomputeDxbcChecksum(candidate)) {
                return false;
            }

            patchedBytecode.swap(candidate);
            return true;
        } catch (...) {
            patchedBytecode.clear();
            return false;
        }
    }
}

#include "fixes/DirectionalShadowFix.h"

#include "fixes/DxbcChecksum.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <optional>

namespace gpfix::fixes
{
    namespace
    {
        constexpr std::size_t kDeclaredSizeOffset = 24;
        constexpr std::size_t kChunkCountOffset = 28;
        constexpr std::size_t kChunkOffsetsOffset = 32;
        constexpr std::uint32_t kShexTag = 0x58454853u;
        constexpr std::uint32_t kShdrTag = 0x52444853u;

        // Exact unique stock context at file offset 0xE74 in the active
        // 9,388-byte FO4VR directional-light shader:
        //   lt r6.z, r2.y, cb2[12].y
        //   if_nz r6.z
        constexpr std::array<std::uint32_t, 11> kStockFinalCascadeCutoff{
            0x08000031u,
            0x00100042u,
            0x00000006u,
            0x0010001Au,
            0x00000002u,
            0x0020801Au,
            0x00000002u,
            0x0000000Cu,
            0x0304001Fu,
            0x0010002Au,
            0x00000006u,
        };

        // Preserve the comparison and every nested instruction, but force the
        // immediately following IF predicate true. This changes only final-
        // cascade eligibility. PCF, overlap, radial fade, stereo matrices,
        // atlas resources, and the 3,248-byte companion pass remain stock.
        constexpr std::array<std::uint32_t, 11>
            kFinalCascadeCutoffBypassed{
                0x08000031u,
                0x00100042u,
                0x00000006u,
                0x0010001Au,
                0x00000002u,
                0x0020801Au,
                0x00000002u,
                0x0000000Cu,
                0x0304001Fu,
                0x00004001u,
                0x3F800000u,
            };

        [[nodiscard]] bool readU32(
            std::span<const std::byte> bytes,
            std::size_t offset,
            std::uint32_t& value) noexcept
        {
            if (offset > bytes.size() || sizeof(value) > bytes.size() - offset) {
                return false;
            }
            std::memcpy(&value, bytes.data() + offset, sizeof(value));
            return true;
        }

        [[nodiscard]] bool writeU32(
            std::span<std::byte> bytes,
            std::size_t offset,
            std::uint32_t value) noexcept
        {
            if (offset > bytes.size() || sizeof(value) > bytes.size() - offset) {
                return false;
            }
            std::memcpy(bytes.data() + offset, &value, sizeof(value));
            return true;
        }

        struct ShaderChunk
        {
            std::size_t payloadOffset{};
            std::size_t wordCount{};
        };

        [[nodiscard]] std::optional<ShaderChunk> findShaderChunk(
            std::span<const std::byte> bytes) noexcept
        {
            constexpr std::array<std::byte, 4> magic{
                std::byte{ 0x44 },
                std::byte{ 0x58 },
                std::byte{ 0x42 },
                std::byte{ 0x43 },
            };
            std::uint32_t declaredSize{};
            std::uint32_t chunkCount{};
            if (bytes.size() < kChunkOffsetsOffset ||
                !std::equal(magic.begin(), magic.end(), bytes.begin()) ||
                !readU32(bytes, kDeclaredSizeOffset, declaredSize) ||
                declaredSize != bytes.size() ||
                !readU32(bytes, kChunkCountOffset, chunkCount) ||
                chunkCount == 0 ||
                chunkCount > (bytes.size() - kChunkOffsetsOffset) /
                    sizeof(std::uint32_t)) {
                return std::nullopt;
            }

            const auto headerSize = kChunkOffsetsOffset +
                static_cast<std::size_t>(chunkCount) * sizeof(std::uint32_t);
            std::optional<ShaderChunk> shaderChunk;
            for (std::uint32_t index = 0; index < chunkCount; ++index) {
                std::uint32_t offset{};
                std::uint32_t tag{};
                std::uint32_t payloadSize{};
                if (!readU32(
                        bytes,
                        kChunkOffsetsOffset +
                            static_cast<std::size_t>(index) *
                                sizeof(std::uint32_t),
                        offset) ||
                    offset < headerSize || offset > bytes.size() ||
                    8 > bytes.size() - offset ||
                    !readU32(bytes, offset, tag) ||
                    !readU32(bytes, offset + 4, payloadSize) ||
                    payloadSize > bytes.size() - offset - 8) {
                    return std::nullopt;
                }
                if (tag != kShexTag && tag != kShdrTag) {
                    continue;
                }
                if (shaderChunk || payloadSize < 2 * sizeof(std::uint32_t) ||
                    payloadSize % sizeof(std::uint32_t) != 0) {
                    return std::nullopt;
                }
                const auto payloadOffset = static_cast<std::size_t>(offset) + 8;
                std::uint32_t declaredWordCount{};
                if (!readU32(
                        bytes,
                        payloadOffset + sizeof(std::uint32_t),
                        declaredWordCount) ||
                    declaredWordCount != payloadSize / sizeof(std::uint32_t)) {
                    return std::nullopt;
                }
                shaderChunk = ShaderChunk{
                    payloadOffset,
                    declaredWordCount,
                };
            }
            return shaderChunk;
        }

        template <std::size_t Size>
        [[nodiscard]] std::optional<std::size_t> findUniqueSequence(
            std::span<const std::byte> bytes,
            const ShaderChunk& chunk,
            const std::array<std::uint32_t, Size>& sequence) noexcept
        {
            if (sequence.size() > chunk.wordCount) {
                return std::nullopt;
            }
            std::optional<std::size_t> match;
            for (std::size_t word = 2;
                 word <= chunk.wordCount - sequence.size();
                 ++word) {
                const auto offset = chunk.payloadOffset +
                    word * sizeof(std::uint32_t);
                bool equal = true;
                for (std::size_t index = 0; index < sequence.size(); ++index) {
                    std::uint32_t value{};
                    if (!readU32(
                            bytes,
                            offset + index * sizeof(std::uint32_t),
                            value) ||
                        value != sequence[index]) {
                        equal = false;
                        break;
                    }
                }
                if (!equal) {
                    continue;
                }
                if (match) {
                    return std::nullopt;
                }
                match = offset;
            }
            return match;
        }
    }

    bool patchStockDirectionalShadowFinalCascadeCutoff(
        std::span<const std::byte> stockBytecode,
        std::vector<std::byte>& patchedBytecode) noexcept
    {
        patchedBytecode.clear();
        const auto shaderChunk = findShaderChunk(stockBytecode);
        if (!shaderChunk) {
            return false;
        }
        const auto cutoffOffset = findUniqueSequence(
            stockBytecode,
            *shaderChunk,
            kStockFinalCascadeCutoff);
        if (!cutoffOffset) {
            return false;
        }

        auto candidate = std::vector<std::byte>{
            stockBytecode.begin(),
            stockBytecode.end(),
        };
        auto candidateBytes = std::span<std::byte>{ candidate };
        constexpr std::size_t predicateOperandIndex = 9;
        constexpr std::size_t predicateValueIndex = 10;
        if (!writeU32(
                candidateBytes,
                *cutoffOffset +
                    predicateOperandIndex * sizeof(std::uint32_t),
                kFinalCascadeCutoffBypassed[predicateOperandIndex]) ||
            !writeU32(
                candidateBytes,
                *cutoffOffset +
                    predicateValueIndex * sizeof(std::uint32_t),
                kFinalCascadeCutoffBypassed[predicateValueIndex]) ||
            !recomputeDxbcChecksum(candidateBytes)) {
            return false;
        }

        const auto patchedChunk = findShaderChunk(candidate);
        const auto patchedOffset = patchedChunk ?
            findUniqueSequence(
                candidate,
                *patchedChunk,
                kFinalCascadeCutoffBypassed) :
            std::nullopt;
        if (!patchedChunk || patchedChunk->wordCount != shaderChunk->wordCount ||
            candidate.size() != stockBytecode.size() || !patchedOffset ||
            findUniqueSequence(
                candidate,
                *patchedChunk,
                kStockFinalCascadeCutoff)) {
            return false;
        }

        patchedBytecode.swap(candidate);
        return true;
    }

    DirectionalShadowBytecodeSelection selectDirectionalShadowPixelShader(
        const void* bytecode,
        std::size_t bytecodeLength,
        std::vector<std::byte>& patchStorage) noexcept
    {
        patchStorage.clear();
        const auto identity =
            diagnostics::identifyShader(bytecode, bytecodeLength);
        if (!diagnostics::isStockDirectionalShadowPixel(identity)) {
            return {
                bytecode,
                bytecodeLength,
                DirectionalShadowReplacement::none,
                false,
            };
        }

        const auto stockBytes = std::span<const std::byte>{
            static_cast<const std::byte*>(bytecode),
            bytecodeLength,
        };
        if (!patchStockDirectionalShadowFinalCascadeCutoff(
                stockBytes,
                patchStorage)) {
            return {
                bytecode,
                bytecodeLength,
                DirectionalShadowReplacement::activeFinalCascadeCutoffDiagnostic,
                false,
            };
        }
        return {
            patchStorage.data(),
            patchStorage.size(),
            DirectionalShadowReplacement::activeFinalCascadeCutoffDiagnostic,
            true,
        };
    }
}

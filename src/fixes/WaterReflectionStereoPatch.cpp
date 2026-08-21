#include "fixes/WaterReflectionStereoPatch.h"

#include "fixes/DxbcChecksum.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <limits>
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

        // Exact stock visible-water reflection samples:
        // sample_l r4, r1.xyxx, t9, s9, l(0)
        // sample_l r5, r1.xyxx, t10, s10, l(0)
        // t9 and t10 are live 2688x1440 planar-reflection textures while the
        // shader writes a 5376x2880 packed stereo target. Stock r1.x is the
        // packed-atlas coordinate, so each eye reads a different half.
        constexpr std::array<std::uint32_t, 26> kStockReflectionSamples{
            0x8D000048u, 0x800000C2u, 0x00155543u, 0x001000F2u,
            0x00000004u, 0x00100046u, 0x00000001u, 0x00107E46u,
            0x00000009u, 0x00106000u, 0x00000009u, 0x00004001u,
            0x00000000u,
            0x8D000048u, 0x800000C2u, 0x00155543u, 0x001000F2u,
            0x00000005u, 0x00100046u, 0x00000001u, 0x00107E46u,
            0x0000000Au, 0x00106000u, 0x0000000Au, 0x00004001u,
            0x00000000u,
        };

        // r7.x is the stock eye-half-local packed X in [0,0.5]. Keep the
        // stock vertical coordinate bit-for-bit. r10 is unused until after
        // both native reflection samples.
        // mul r10.x, r7.x, l(2)
        // mov r10.y, r1.y
        constexpr std::array<std::uint32_t, 12> kStereoLocalUv{
            0x07000038u, 0x00100012u, 0x0000000Au, 0x0010000Au,
            0x00000007u, 0x00004001u, 0x40000000u,
            0x05000036u, 0x00100022u, 0x0000000Au, 0x0010001Au,
            0x00000001u,
        };

        // The stock instructions with only their coordinate operands changed
        // from r1.xyxx to the eye-local r10.xyxx constructed above.
        constexpr std::array<std::uint32_t, 26> kStereoReflectionSamples{
            0x8D000048u, 0x800000C2u, 0x00155543u, 0x001000F2u,
            0x00000004u, 0x00100046u, 0x0000000Au, 0x00107E46u,
            0x00000009u, 0x00106000u, 0x00000009u, 0x00004001u,
            0x00000000u,
            0x8D000048u, 0x800000C2u, 0x00155543u, 0x001000F2u,
            0x00000005u, 0x00100046u, 0x0000000Au, 0x00107E46u,
            0x0000000Au, 0x00106000u, 0x0000000Au, 0x00004001u,
            0x00000000u,
        };

        struct Chunk final
        {
            std::uint32_t offset{};
            std::uint32_t size{};
            std::uint32_t tag{};
        };

        [[nodiscard]] bool readU32(
            const std::span<const std::byte> bytes,
            const std::size_t offset,
            std::uint32_t& value) noexcept
        {
            if (offset > bytes.size() || sizeof(value) > bytes.size() - offset) {
                return false;
            }
            std::memcpy(&value, bytes.data() + offset, sizeof(value));
            return true;
        }

        [[nodiscard]] bool writeU32(
            const std::span<std::byte> bytes,
            const std::size_t offset,
            const std::uint32_t value) noexcept
        {
            if (offset > bytes.size() || sizeof(value) > bytes.size() - offset) {
                return false;
            }
            std::memcpy(bytes.data() + offset, &value, sizeof(value));
            return true;
        }

        template <std::size_t Size>
        [[nodiscard]] std::optional<std::size_t> findUniqueSequence(
            const std::span<const std::uint32_t> words,
            const std::array<std::uint32_t, Size>& sequence) noexcept
        {
            std::optional<std::size_t> match;
            if (sequence.size() > words.size()) {
                return match;
            }
            for (std::size_t index = 0;
                 index <= words.size() - sequence.size();
                 ++index) {
                if (!std::equal(
                        sequence.begin(),
                        sequence.end(),
                        words.begin() + index)) {
                    continue;
                }
                if (match) {
                    return std::nullopt;
                }
                match = index;
            }
            return match;
        }

        [[nodiscard]] bool validateChunks(
            const std::span<const std::byte> bytes,
            std::vector<Chunk>& chunks,
            std::size_t& shaderChunkIndex) noexcept
        {
            std::uint32_t declaredSize{};
            std::uint32_t chunkCount{};
            if (bytes.size() < kChunkOffsetsOffset ||
                !readU32(bytes, kDeclaredSizeOffset, declaredSize) ||
                declaredSize != bytes.size() ||
                !readU32(bytes, kChunkCountOffset, chunkCount) ||
                chunkCount == 0 ||
                chunkCount > (bytes.size() - kChunkOffsetsOffset) /
                    sizeof(std::uint32_t)) {
                return false;
            }

            const auto headerSize = kChunkOffsetsOffset +
                static_cast<std::size_t>(chunkCount) * sizeof(std::uint32_t);
            chunks.clear();
            chunks.reserve(chunkCount);
            std::optional<std::size_t> shaderIndex;
            for (std::uint32_t index = 0; index < chunkCount; ++index) {
                Chunk chunk{};
                if (!readU32(
                        bytes,
                        kChunkOffsetsOffset +
                            static_cast<std::size_t>(index) *
                                sizeof(std::uint32_t),
                        chunk.offset) ||
                    chunk.offset < headerSize ||
                    !readU32(bytes, chunk.offset, chunk.tag) ||
                    !readU32(bytes, chunk.offset + 4, chunk.size) ||
                    chunk.offset > bytes.size() ||
                    8 > bytes.size() - chunk.offset ||
                    chunk.size > bytes.size() - chunk.offset - 8) {
                    return false;
                }
                if (chunk.tag == kShexTag || chunk.tag == kShdrTag) {
                    if (shaderIndex) {
                        return false;
                    }
                    shaderIndex = chunks.size();
                }
                chunks.push_back(chunk);
            }
            if (!shaderIndex) {
                return false;
            }

            auto sortedChunks = chunks;
            std::ranges::sort(sortedChunks, {}, &Chunk::offset);
            for (std::size_t index = 1; index < sortedChunks.size(); ++index) {
                const auto previousEnd =
                    static_cast<std::size_t>(sortedChunks[index - 1].offset) +
                    8 + sortedChunks[index - 1].size;
                if (sortedChunks[index].offset < previousEnd) {
                    return false;
                }
            }
            shaderChunkIndex = *shaderIndex;
            return true;
        }
    }

    bool patchStockWaterReflectionStereoUv(
        const std::span<const std::byte> stockBytecode,
        std::vector<std::byte>& patchedBytecode) noexcept
    {
        patchedBytecode.clear();
        try {
            std::vector<Chunk> chunks;
            std::size_t shaderChunkIndex{};
            if (!validateChunks(stockBytecode, chunks, shaderChunkIndex)) {
                return false;
            }
            const auto& shaderChunk = chunks[shaderChunkIndex];
            if (shaderChunk.size < 2 * sizeof(std::uint32_t) ||
                shaderChunk.size % sizeof(std::uint32_t) != 0) {
                return false;
            }

            const auto shaderPayloadOffset =
                static_cast<std::size_t>(shaderChunk.offset) + 8;
            std::vector<std::uint32_t> words(
                shaderChunk.size / sizeof(std::uint32_t));
            std::memcpy(
                words.data(),
                stockBytecode.data() + shaderPayloadOffset,
                shaderChunk.size);
            if (words[1] != words.size()) {
                return false;
            }

            const auto samplePosition = findUniqueSequence(
                std::span<const std::uint32_t>{ words },
                kStockReflectionSamples);
            if (!samplePosition) {
                return false;
            }
            words.erase(
                words.begin() + *samplePosition,
                words.begin() + *samplePosition +
                    kStockReflectionSamples.size());
            words.insert(
                words.begin() + *samplePosition,
                kStereoLocalUv.begin(),
                kStereoLocalUv.end());
            words.insert(
                words.begin() + *samplePosition + kStereoLocalUv.size(),
                kStereoReflectionSamples.begin(),
                kStereoReflectionSamples.end());
            if (words.size() >
                (std::numeric_limits<std::uint32_t>::max)()) {
                return false;
            }
            words[1] = static_cast<std::uint32_t>(words.size());

            const auto newShaderSize = words.size() * sizeof(std::uint32_t);
            const auto growth = newShaderSize - shaderChunk.size;
            if (growth >
                    (std::numeric_limits<std::uint32_t>::max)() -
                        stockBytecode.size() ||
                stockBytecode.size() + growth >
                    (std::numeric_limits<std::uint32_t>::max)()) {
                return false;
            }
            const auto oldShaderEnd = shaderPayloadOffset + shaderChunk.size;
            std::vector<std::byte> candidate;
            candidate.reserve(stockBytecode.size() + growth);
            candidate.insert(
                candidate.end(),
                stockBytecode.begin(),
                stockBytecode.begin() + shaderPayloadOffset);
            const auto* newShaderBytes = reinterpret_cast<const std::byte*>(
                words.data());
            candidate.insert(
                candidate.end(),
                newShaderBytes,
                newShaderBytes + newShaderSize);
            candidate.insert(
                candidate.end(),
                stockBytecode.begin() + oldShaderEnd,
                stockBytecode.end());

            if (!writeU32(
                    candidate,
                    kDeclaredSizeOffset,
                    static_cast<std::uint32_t>(candidate.size())) ||
                !writeU32(
                    candidate,
                    static_cast<std::size_t>(shaderChunk.offset) + 4,
                    static_cast<std::uint32_t>(newShaderSize))) {
                return false;
            }
            for (std::size_t index = 0; index < chunks.size(); ++index) {
                if (chunks[index].offset <= shaderChunk.offset) {
                    continue;
                }
                if (growth >
                    (std::numeric_limits<std::uint32_t>::max)() -
                        chunks[index].offset ||
                    !writeU32(
                        candidate,
                        kChunkOffsetsOffset +
                            index * sizeof(std::uint32_t),
                        chunks[index].offset +
                            static_cast<std::uint32_t>(growth))) {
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

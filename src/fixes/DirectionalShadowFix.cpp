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

        // Exact unique suffix of the stock radial/distance fade at SHEX word
        // 5386 in the accepted 26,152-byte FO4VR directional-light shader:
        //   add r0.w, r0.w, l(-1.0)
        //   mad r0.w, r1.w, r0.w, l(1.0)
        // The incoming r0.w is the fully evaluated cascade-shadow result and
        // r1.w is the high-power radial confidence term.
        constexpr std::array<std::uint32_t, 16> kStockRadialDistanceFade{
            0x07000000u,
            0x00100082u,
            0x00000000u,
            0x0010003Au,
            0x00000000u,
            0x00004001u,
            0xBF800000u,
            0x09000032u,
            0x00100082u,
            0x00000000u,
            0x0010003Au,
            0x00000001u,
            0x0010003Au,
            0x00000000u,
            0x00004001u,
            0x3F800000u,
        };

        // Preserve all cascade selection, PCF, split blending, and distance
        // calculations. The MUL copies the pre-fade shadow value without the
        // fractional round trip of (shadow - 1) + 1, and the following MAD
        // publishes that value while preserving the instruction shape. The
        // computed r1.w is overwritten before its next read.
        constexpr std::array<std::uint32_t, 16> kRadialDistanceFadeBypassed{
            0x07000038u,
            0x00100082u,
            0x00000000u,
            0x0010003Au,
            0x00000000u,
            0x00004001u,
            0x3F800000u,
            0x09000032u,
            0x00100082u,
            0x00000000u,
            0x00004001u,
            0x00000000u,
            0x0010003Au,
            0x00000000u,
            0x0010003Au,
            0x00000000u,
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
                    declaredWordCount !=
                        payloadSize / sizeof(std::uint32_t)) {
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

    bool patchStockDirectionalShadowRadialDistanceFade(
        std::span<const std::byte> stockBytecode,
        std::vector<std::byte>& patchedBytecode) noexcept
    {
        patchedBytecode.clear();
        const auto shaderChunk = findShaderChunk(stockBytecode);
        if (!shaderChunk) {
            return false;
        }
        const auto fadeOffset = findUniqueSequence(
            stockBytecode,
            *shaderChunk,
            kStockRadialDistanceFade);
        if (!fadeOffset) {
            return false;
        }

        auto candidate = std::vector<std::byte>{
            stockBytecode.begin(),
            stockBytecode.end(),
        };
        auto candidateBytes = std::span<std::byte>{ candidate };
        for (std::size_t index = 0;
             index < kRadialDistanceFadeBypassed.size();
             ++index) {
            if (!writeU32(
                    candidateBytes,
                    *fadeOffset + index * sizeof(std::uint32_t),
                    kRadialDistanceFadeBypassed[index])) {
                return false;
            }
        }
        if (!recomputeDxbcChecksum(candidateBytes)) {
            return false;
        }

        const auto patchedChunk = findShaderChunk(candidate);
        const auto patchedOffset = patchedChunk ?
            findUniqueSequence(
                candidate,
                *patchedChunk,
                kRadialDistanceFadeBypassed) :
            std::nullopt;
        if (!patchedChunk || patchedChunk->wordCount != shaderChunk->wordCount ||
            candidate.size() != stockBytecode.size() || !patchedOffset ||
            findUniqueSequence(
                candidate,
                *patchedChunk,
                kStockRadialDistanceFade)) {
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
        if (!isStockDirectionalShadowPixel(identity)) {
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
        if (!patchStockDirectionalShadowRadialDistanceFade(
                stockBytes,
                patchStorage)) {
            return {
                bytecode,
                bytecodeLength,
                DirectionalShadowReplacement::radialDistanceFadeDiagnostic,
                false,
            };
        }
        return {
            patchStorage.data(),
            patchStorage.size(),
            DirectionalShadowReplacement::radialDistanceFadeDiagnostic,
            true,
        };
    }
}

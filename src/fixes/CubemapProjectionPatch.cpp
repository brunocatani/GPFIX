#include "fixes/CubemapProjectionPatch.h"

#include "fixes/DxbcChecksum.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <optional>

namespace gpfix::fixes
{
    namespace
    {
        constexpr std::uint32_t kShexTag = 0x58454853u;
        constexpr std::uint32_t kShdrTag = 0x52444853u;
        constexpr std::size_t kDeclaredSizeOffset = 24;
        constexpr std::size_t kChunkCountOffset = 28;
        constexpr std::size_t kChunkOffsetsOffset = 32;

        // Exact stock: ishl r1.w, v1.x, l(2). This selects four b12 rows per
        // EYEINDEX for inverse projection while the later EYEINDEX use still
        // converts packed X into the correct local half.
        constexpr std::array<std::uint32_t, 7> kStockEyeMatrixSelector{
            0x07000029u,
            0x00100082u,
            0x00000001u,
            0x0010100Au,
            0x00000001u,
            0x00004001u,
            0x00000002u,
        };

        // Same-width diagnostic: and r1.w, v1.x, l(0). It deterministically
        // selects the left-eye b12 rows for both eyes without changing any
        // instruction offsets, declarations, resources, or later eye logic.
        constexpr std::array<std::uint32_t, 7> kSharedEyeMatrixSelector{
            0x07000001u,
            0x00100082u,
            0x00000001u,
            0x0010100Au,
            0x00000001u,
            0x00004001u,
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

        [[nodiscard]] bool findShaderProgram(
            std::span<const std::byte> bytecode,
            std::size_t& programOffset,
            std::size_t& programSize) noexcept
        {
            constexpr std::array<std::byte, 4> magic{
                std::byte{ 'D' },
                std::byte{ 'X' },
                std::byte{ 'B' },
                std::byte{ 'C' },
            };
            std::uint32_t declaredSize{};
            std::uint32_t chunkCount{};
            if (bytecode.size() < kChunkOffsetsOffset ||
                !std::equal(magic.begin(), magic.end(), bytecode.begin()) ||
                !readU32(bytecode, kDeclaredSizeOffset, declaredSize) ||
                declaredSize != bytecode.size() ||
                !readU32(bytecode, kChunkCountOffset, chunkCount) ||
                chunkCount == 0 ||
                chunkCount >
                    (bytecode.size() - kChunkOffsetsOffset) /
                        sizeof(std::uint32_t)) {
                return false;
            }

            std::optional<std::size_t> shaderOffset;
            std::size_t shaderSize{};
            for (std::uint32_t index = 0; index < chunkCount; ++index) {
                std::uint32_t chunkOffset{};
                std::uint32_t chunkTag{};
                std::uint32_t chunkSize{};
                if (!readU32(
                        bytecode,
                        kChunkOffsetsOffset +
                            static_cast<std::size_t>(index) *
                                sizeof(std::uint32_t),
                        chunkOffset) ||
                    chunkOffset > bytecode.size() ||
                    8 > bytecode.size() - chunkOffset ||
                    !readU32(bytecode, chunkOffset, chunkTag) ||
                    !readU32(bytecode, chunkOffset + 4, chunkSize) ||
                    chunkSize > bytecode.size() - chunkOffset - 8) {
                    return false;
                }
                if (chunkTag != kShexTag && chunkTag != kShdrTag) {
                    continue;
                }
                if (shaderOffset) {
                    return false;
                }
                shaderOffset = static_cast<std::size_t>(chunkOffset) + 8;
                shaderSize = chunkSize;
            }
            if (!shaderOffset || shaderSize < 2 * sizeof(std::uint32_t) ||
                shaderSize % sizeof(std::uint32_t) != 0) {
                return false;
            }
            programOffset = *shaderOffset;
            programSize = shaderSize;
            return true;
        }
    }

    bool patchStockCubemapProjectionPixel(
        std::span<const std::byte> stockBytecode,
        std::vector<std::byte>& patchedBytecode) noexcept
    {
        patchedBytecode.clear();
        try {
            std::size_t programOffset{};
            std::size_t programSize{};
            if (!findShaderProgram(
                    stockBytecode,
                    programOffset,
                    programSize)) {
                return false;
            }

            std::vector<std::uint32_t> words(
                programSize / sizeof(std::uint32_t));
            std::memcpy(
                words.data(),
                stockBytecode.data() + programOffset,
                programSize);
            if (words[1] != words.size()) {
                return false;
            }

            std::optional<std::size_t> selectorPosition;
            for (std::size_t index = 0;
                 index + kStockEyeMatrixSelector.size() <= words.size();
                 ++index) {
                if (!std::equal(
                        kStockEyeMatrixSelector.begin(),
                        kStockEyeMatrixSelector.end(),
                        words.begin() + index)) {
                    continue;
                }
                if (selectorPosition) {
                    return false;
                }
                selectorPosition = index;
            }
            if (!selectorPosition) {
                return false;
            }

            std::copy(
                kSharedEyeMatrixSelector.begin(),
                kSharedEyeMatrixSelector.end(),
                words.begin() + *selectorPosition);
            patchedBytecode.assign(
                stockBytecode.begin(), stockBytecode.end());
            std::memcpy(
                patchedBytecode.data() + programOffset,
                words.data(),
                programSize);
            if (!recomputeDxbcChecksum(patchedBytecode)) {
                patchedBytecode.clear();
                return false;
            }
            return true;
        } catch (...) {
            patchedBytecode.clear();
            return false;
        }
    }
}

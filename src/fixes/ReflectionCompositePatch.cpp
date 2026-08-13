#include "fixes/ReflectionCompositePatch.h"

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

        // The regular DFComposite permutations originally declare only rows
        // 0..50 even though the live camera buffer also contains both current
        // eye origins at rows 59 and 60. Expand the declaration without
        // changing the bound buffer or any resource signature.
        constexpr std::array<std::uint32_t, 4>
            kStockRegularCameraDeclaration{
                0x04000859u,
                0x00208E46u,
                0x0000000Cu,
                0x00000033u,
            };
        constexpr std::array<std::uint32_t, 4>
            kCyclopeanRegularCameraDeclaration{
                0x04000859u,
                0x00208E46u,
                0x0000000Cu,
                0x0000003Du,
            };

        // Conditional siblings already expose all required camera rows.
        constexpr std::array<std::uint32_t, 4>
            kConditionalCameraDeclaration{
                0x04000859u,
                0x00208E46u,
                0x0000000Cu,
                0x0000004Du,
            };

        // Exact stock instruction at SHEX word 693:
        // sample_l r4.xyz, r5.xyzw, t8.xyzw, s8, r0.z
        constexpr std::array<std::uint32_t, 13> kStockCubemapSample{
            0x8D000048u,
            0x80000282u,
            0x00155543u,
            0x00100072u,
            0x00000004u,
            0x00100E46u,
            0x00000005u,
            0x00107E46u,
            0x00000008u,
            0x00106000u,
            0x00000008u,
            0x0010002Au,
            0x00000000u,
        };

        // Stock eye-matrix selector:
        // ishl r1.w, v1.x, l(2)
        constexpr std::array<std::uint32_t, 7> kStockEyeMatrixOffset{
            0x07000029u,
            0x00100082u,
            0x00000001u,
            0x0010100Au,
            0x00000001u,
            0x00004001u,
            0x00000002u,
        };

        // Derive the 0-or-4 matrix offset from packed render-target X:
        // ge  r1.w, r0.x, l(0.5)
        // and r1.w, r1.w, l(4)
        // The comparison produces 0 or 0xffffffff; masking produces the exact
        // dynamic CB12 row offset expected by the stock shader.
        constexpr std::array<std::uint32_t, 14>
            kPackedEyeMatrixOffset{
                0x0700001Du,
                0x00100082u,
                0x00000001u,
                0x0010000Au,
                0x00000000u,
                0x00004001u,
                0x3F000000u,
                0x07000001u,
                0x00100082u,
                0x00000001u,
                0x0010003Au,
                0x00000001u,
                0x00004001u,
                0x00000004u,
            };

        // Stock local-X eye selector:
        // mov r0.z, v1.x
        constexpr std::array<std::uint32_t, 5> kStockEyeLocalIndex{
            0x05000036u,
            0x00100042u,
            0x00000000u,
            0x0010100Au,
            0x00000001u,
        };

        // Recover the 0-or-1 local-X selector from the matrix offset:
        // ushr r0.z, r1.w, l(2)
        constexpr std::array<std::uint32_t, 7> kPackedEyeLocalIndex{
            0x07000055u,
            0x00100042u,
            0x00000000u,
            0x0010003Au,
            0x00000001u,
            0x00004001u,
            0x00000002u,
        };

        // Exact stock position reconstruction immediately before the regular
        // permutation normalizes the surface-to-eye vector.
        constexpr std::array<std::uint32_t, 7>
            kStockRegularPositionReconstruction{
                0x0700000Eu,
                0x00100072u,
                0x00000004u,
                0x00100246u,
                0x00000005u,
                0x00100AA6u,
                0x00000000u,
            };

        // Restore the selected eye's origin relative to the midpoint before
        // normalization. CB12[59]/[60] are the live current eye origins;
        // CB12[0..2] rotate their world-space difference into the shared view
        // basis. The existing immediate constants are +0.5/-0.5, selected by
        // the packed-X-derived eye bit retained in r1.w.
        constexpr std::array<std::uint32_t, 56>
            kRegularCyclopeanOriginCorrection{
                // ushr r0.z, r1.w, l(2)
                0x07000055u, 0x00100042u, 0x00000000u, 0x0010003Au,
                0x00000001u, 0x00004001u, 0x00000002u,
                // add r5.xyz, cb12[59].xyzx, -cb12[60].xyzx
                0x0A000000u, 0x00100072u, 0x00000005u, 0x00208246u,
                0x0000000Cu, 0x0000003Bu, 0x80208246u, 0x00000041u,
                0x0000000Cu, 0x0000003Cu,
                // mul r5.xyz, r5.xyzx, icb[r0.z + 0].xxxx
                0x08000038u, 0x00100072u, 0x00000005u, 0x00100246u,
                0x00000005u, 0x00909006u, 0x0010002Au, 0x00000000u,
                // dp3 r6.xyz, cb12[0..2].xyzx, r5.xyzx
                0x08000010u, 0x00100012u, 0x00000006u, 0x00208246u,
                0x0000000Cu, 0x00000000u, 0x00100246u, 0x00000005u,
                0x08000010u, 0x00100022u, 0x00000006u, 0x00208246u,
                0x0000000Cu, 0x00000001u, 0x00100246u, 0x00000005u,
                0x08000010u, 0x00100042u, 0x00000006u, 0x00208246u,
                0x0000000Cu, 0x00000002u, 0x00100246u, 0x00000005u,
                // add r4.xyz, r4.xyzx, r6.xyzx
                0x07000000u, 0x00100072u, 0x00000004u, 0x00100246u,
                0x00000004u, 0x00100246u, 0x00000006u,
            };

        constexpr std::array<std::uint32_t, 7>
            kStockConditionalPositionReconstruction{
                0x0700000Eu,
                0x00100072u,
                0x00000003u,
                0x00100246u,
                0x00000004u,
                0x00100FF6u,
                0x00000000u,
            };

        // The final dot product between the live incident vector and the
        // decoded G-buffer normal. Inserting immediately before this exact
        // instruction keeps the sampled normal live while replacing only the
        // incident-vector input.
        constexpr std::array<std::uint32_t, 7> kStockRegularReflectionDot{
            0x07000010u,
            0x00100042u,
            0x00000000u,
            0x00100346u,
            0x00000004u,
            0x00100246u,
            0x0000000Au,
        };

        // mov r4.xyw, l(0, 0, 0, -1)
        constexpr std::array<std::uint32_t, 8> kRegularConstantIncident{
            0x08000036u,
            0x001000B2u,
            0x00000004u,
            0x00004002u,
            0x00000000u,
            0x00000000u,
            0x00000000u,
            0xBF800000u,
        };

        constexpr std::array<std::uint32_t, 7>
            kStockConditionalReflectionDot{
                0x07000010u,
                0x00100082u,
                0x00000000u,
                0x00100246u,
                0x00000006u,
                0x00100246u,
                0x00000007u,
            };

        // mov r6.xyz, l(0, 0, -1, 0)
        constexpr std::array<std::uint32_t, 8> kConditionalConstantIncident{
            0x08000036u,
            0x00100072u,
            0x00000006u,
            0x00004002u,
            0x00000000u,
            0x00000000u,
            0xBF800000u,
            0x00000000u,
        };

        constexpr std::array<std::uint32_t, 56>
            kConditionalCyclopeanOriginCorrection{
                // ushr r0.w, r1.w, l(2)
                0x07000055u, 0x00100082u, 0x00000000u, 0x0010003Au,
                0x00000001u, 0x00004001u, 0x00000002u,
                // add r4.xyz, cb12[59].xyzx, -cb12[60].xyzx
                0x0A000000u, 0x00100072u, 0x00000004u, 0x00208246u,
                0x0000000Cu, 0x0000003Bu, 0x80208246u, 0x00000041u,
                0x0000000Cu, 0x0000003Cu,
                // mul r4.xyz, r4.xyzx, icb[r0.w + 0].xxxx
                0x08000038u, 0x00100072u, 0x00000004u, 0x00100246u,
                0x00000004u, 0x00909006u, 0x0010003Au, 0x00000000u,
                // dp3 r5.xyz, cb12[0..2].xyzx, r4.xyzx
                0x08000010u, 0x00100012u, 0x00000005u, 0x00208246u,
                0x0000000Cu, 0x00000000u, 0x00100246u, 0x00000004u,
                0x08000010u, 0x00100022u, 0x00000005u, 0x00208246u,
                0x0000000Cu, 0x00000001u, 0x00100246u, 0x00000004u,
                0x08000010u, 0x00100042u, 0x00000005u, 0x00208246u,
                0x0000000Cu, 0x00000002u, 0x00100246u, 0x00000004u,
                // add r3.xyz, r3.xyzx, r5.xyzx
                0x07000000u, 0x00100072u, 0x00000003u, 0x00100246u,
                0x00000003u, 0x00100246u, 0x00000005u,
            };

        // Stock instructions immediately after the t14 sample:
        // alpha = min(t14.a * cb0[2].z, 1)
        // r4 = lerp(r4, t14.rgb * cb0[1].x, alpha)
        constexpr std::array<std::uint32_t, 35> kStockSslrAlphaBlend{
            0x08000038u, 0x00100042u, 0x00000000u, 0x0010003Au,
            0x00000005u, 0x0020802Au, 0x00000000u, 0x00000002u,
            0x07000033u, 0x00100042u, 0x00000000u, 0x0010002Au,
            0x00000000u, 0x00004001u, 0x3F800000u,
            0x0B000032u, 0x00100072u, 0x00000005u, 0x00100246u,
            0x00000005u, 0x00208006u, 0x00000000u, 0x00000001u,
            0x80100246u, 0x00000041u, 0x00000004u,
            0x09000032u, 0x00100072u, 0x00000004u, 0x00100AA6u,
            0x00000000u, 0x00100246u, 0x00000005u, 0x00100246u,
            0x00000004u,
        };

        // Exact stock final RGB output:
        // mul o0.xyz, r0.xxxx, r1.xyzx
        constexpr std::array<std::uint32_t, 7> kStockFinalCompositeOutput{
            0x07000038u,
            0x00102072u,
            0x00000000u,
            0x00100006u,
            0x00000000u,
            0x00100246u,
            0x00000001u,
        };

        // mov o0.xyz, r4.xyzx. The stock cube-array sample and saturation
        // processing leave the processed cubemap in r4. Removing the SSLR
        // blend preserves that value until this direct output.
        constexpr std::array<std::uint32_t, 5> kRawCubemapFinalOutput{
            0x05000036u,
            0x00102072u,
            0x00000000u,
            0x00100246u,
            0x00000004u,
        };

        // Exact stock cube-array sample in the conditional siblings:
        // sample_l r5.xzw, r7.xyzw, t8.xwyz, s8, r0.w
        constexpr std::array<std::uint32_t, 13>
            kConditionalCubemapSample{
                0x8D000048u,
                0x80000282u,
                0x00155543u,
                0x001000D2u,
                0x00000005u,
                0x00100E46u,
                0x00000007u,
                0x001079C6u,
                0x00000008u,
                0x00106000u,
                0x00000008u,
                0x0010003Au,
                0x00000000u,
            };

        // Exact t14 sample in the conditional 11316-byte DFComposite sibling:
        // sample r6.xyzw, r0.xyxx, t14.xyzw, s14
        constexpr std::array<std::uint32_t, 11> kConditionalSslrSample{
            0x8B000045u,
            0x800000C2u,
            0x00155543u,
            0x001000F2u,
            0x00000006u,
            0x00100046u,
            0x00000000u,
            0x00107E46u,
            0x0000000Eu,
            0x00106000u,
            0x0000000Eu,
        };

        // Exact final RGB instruction in that sibling:
        // mad o0.xyz, r0.xxxx, r0.yzwy, r2.xyzx
        constexpr std::array<std::uint32_t, 9>
            kStockConditionalFinalOutput{
                0x09000032u,
                0x00102072u,
                0x00000000u,
                0x00100006u,
                0x00000000u,
                0x00100796u,
                0x00000000u,
                0x00100246u,
                0x00000002u,
            };

        // mov r6.xyzw, r5.xzwx. Stage the processed cubemap in r6 at the stock
        // t14 sample location because later conditional code repurposes r5.
        constexpr std::array<std::uint32_t, 5>
            kConditionalCubemapStage{
                0x05000036u,
                0x001000F2u,
                0x00000006u,
                0x00100386u,
                0x00000005u,
            };

        // mov o0.xyz, r6.xyzx. r6 retains the staged cubemap color throughout
        // the exact conditional layout.
        constexpr std::array<std::uint32_t, 5>
            kConditionalRawCubemapFinalOutput{
                0x05000036u,
                0x00102072u,
                0x00000000u,
                0x00100246u,
                0x00000006u,
            };

        struct Chunk
        {
            std::uint32_t offset{};
            std::uint32_t size{};
            std::uint32_t tag{};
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

        template <std::size_t Size>
        [[nodiscard]] std::optional<std::size_t> findUniqueSequence(
            std::span<const std::uint32_t> words,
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
            std::span<const std::byte> bytes,
            std::vector<Chunk>& chunks,
            std::size_t& shaderChunkIndex) noexcept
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
                    chunk.offset > bytes.size() ||
                    8 > bytes.size() - chunk.offset ||
                    !readU32(bytes, chunk.offset, chunk.tag) ||
                    !readU32(bytes, chunk.offset + 4, chunk.size) ||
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

    bool patchStockReflectionCompositeConstantIncidentCubemap(
        std::span<const std::byte> stockBytecode,
        std::vector<std::byte>& patchedBytecode) noexcept
    {
        patchedBytecode.clear();
        try {
            std::vector<Chunk> chunks;
            std::size_t shaderChunkIndex{};
            if (!validateChunks(
                    stockBytecode,
                    chunks,
                    shaderChunkIndex)) {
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
                kStockCubemapSample);
            const auto regularCameraDeclarationPosition = findUniqueSequence(
                std::span<const std::uint32_t>{ words },
                kStockRegularCameraDeclaration);
            const auto conditionalCameraDeclarationPosition =
                findUniqueSequence(
                    std::span<const std::uint32_t>{ words },
                    kConditionalCameraDeclaration);
            const auto eyeMatrixPosition = findUniqueSequence(
                std::span<const std::uint32_t>{ words },
                kStockEyeMatrixOffset);
            const auto eyeLocalPosition = findUniqueSequence(
                std::span<const std::uint32_t>{ words },
                kStockEyeLocalIndex);
            const auto blendPosition = findUniqueSequence(
                std::span<const std::uint32_t>{ words },
                kStockSslrAlphaBlend);
            const auto outputPosition = findUniqueSequence(
                std::span<const std::uint32_t>{ words },
                kStockFinalCompositeOutput);
            const auto regularReconstructionPosition = findUniqueSequence(
                std::span<const std::uint32_t>{ words },
                kStockRegularPositionReconstruction);
            const auto conditionalSamplePosition = findUniqueSequence(
                std::span<const std::uint32_t>{ words },
                kConditionalSslrSample);
            const auto conditionalCubemapPosition = findUniqueSequence(
                std::span<const std::uint32_t>{ words },
                kConditionalCubemapSample);
            const auto conditionalOutputPosition = findUniqueSequence(
                std::span<const std::uint32_t>{ words },
                kStockConditionalFinalOutput);
            const auto conditionalReconstructionPosition = findUniqueSequence(
                std::span<const std::uint32_t>{ words },
                kStockConditionalPositionReconstruction);
            const auto regularReflectionDotPosition = findUniqueSequence(
                std::span<const std::uint32_t>{ words },
                kStockRegularReflectionDot);
            const auto conditionalReflectionDotPosition = findUniqueSequence(
                std::span<const std::uint32_t>{ words },
                kStockConditionalReflectionDot);
            const auto regularLayout = samplePosition &&
                regularCameraDeclarationPosition && eyeMatrixPosition &&
                eyeLocalPosition && regularReconstructionPosition &&
                regularReflectionDotPosition && blendPosition &&
                outputPosition &&
                *eyeMatrixPosition + kStockEyeMatrixOffset.size() <=
                    *eyeLocalPosition &&
                *eyeLocalPosition + kStockEyeLocalIndex.size() <=
                    *regularReconstructionPosition &&
                *regularReconstructionPosition +
                        kStockRegularPositionReconstruction.size() <=
                    *regularReflectionDotPosition &&
                *regularReflectionDotPosition +
                        kStockRegularReflectionDot.size() <=
                    *samplePosition &&
                *samplePosition + kStockCubemapSample.size() <=
                    *blendPosition &&
                *blendPosition + kStockSslrAlphaBlend.size() <=
                    *outputPosition;
            const auto conditionalLayout = conditionalCubemapPosition &&
                conditionalCameraDeclarationPosition && eyeMatrixPosition &&
                eyeLocalPosition && conditionalReconstructionPosition &&
                conditionalReflectionDotPosition &&
                conditionalSamplePosition && conditionalOutputPosition &&
                *eyeMatrixPosition + kStockEyeMatrixOffset.size() <=
                    *eyeLocalPosition &&
                *eyeLocalPosition + kStockEyeLocalIndex.size() <=
                    *conditionalReconstructionPosition &&
                *conditionalReconstructionPosition +
                        kStockConditionalPositionReconstruction.size() <=
                    *conditionalReflectionDotPosition &&
                *conditionalReflectionDotPosition +
                        kStockConditionalReflectionDot.size() <=
                    *conditionalCubemapPosition &&
                *conditionalCubemapPosition +
                        kConditionalCubemapSample.size() <=
                    *conditionalSamplePosition &&
                *conditionalSamplePosition + kConditionalSslrSample.size() <=
                    *conditionalOutputPosition;
            if (regularLayout == conditionalLayout) {
                return false;
            }
            if (regularLayout) {
                words.erase(
                    words.begin() + *outputPosition,
                    words.begin() + *outputPosition +
                        kStockFinalCompositeOutput.size());
                words.insert(
                    words.begin() + *outputPosition,
                    kRawCubemapFinalOutput.begin(),
                    kRawCubemapFinalOutput.end());
                words.erase(
                    words.begin() + *blendPosition,
                    words.begin() + *blendPosition +
                        kStockSslrAlphaBlend.size());
                words.insert(
                    words.begin() + *regularReflectionDotPosition,
                    kRegularConstantIncident.begin(),
                    kRegularConstantIncident.end());
                words.insert(
                    words.begin() + *regularReconstructionPosition +
                        kStockRegularPositionReconstruction.size(),
                    kRegularCyclopeanOriginCorrection.begin(),
                    kRegularCyclopeanOriginCorrection.end());
                words.erase(
                    words.begin() + *eyeLocalPosition,
                    words.begin() + *eyeLocalPosition +
                        kStockEyeLocalIndex.size());
                words.insert(
                    words.begin() + *eyeLocalPosition,
                    kPackedEyeLocalIndex.begin(),
                    kPackedEyeLocalIndex.end());
                words.erase(
                    words.begin() + *eyeMatrixPosition,
                    words.begin() + *eyeMatrixPosition +
                        kStockEyeMatrixOffset.size());
                words.insert(
                    words.begin() + *eyeMatrixPosition,
                    kPackedEyeMatrixOffset.begin(),
                    kPackedEyeMatrixOffset.end());
                words.erase(
                    words.begin() + *regularCameraDeclarationPosition,
                    words.begin() + *regularCameraDeclarationPosition +
                        kStockRegularCameraDeclaration.size());
                words.insert(
                    words.begin() + *regularCameraDeclarationPosition,
                    kCyclopeanRegularCameraDeclaration.begin(),
                    kCyclopeanRegularCameraDeclaration.end());
            } else {
                words.erase(
                    words.begin() + *conditionalOutputPosition,
                    words.begin() + *conditionalOutputPosition +
                        kStockConditionalFinalOutput.size());
                words.insert(
                    words.begin() + *conditionalOutputPosition,
                    kConditionalRawCubemapFinalOutput.begin(),
                    kConditionalRawCubemapFinalOutput.end());
                words.erase(
                    words.begin() + *conditionalSamplePosition,
                    words.begin() + *conditionalSamplePosition +
                        kConditionalSslrSample.size());
                words.insert(
                    words.begin() + *conditionalSamplePosition,
                    kConditionalCubemapStage.begin(),
                    kConditionalCubemapStage.end());
                words.insert(
                    words.begin() + *conditionalReflectionDotPosition,
                    kConditionalConstantIncident.begin(),
                    kConditionalConstantIncident.end());
                words.insert(
                    words.begin() + *conditionalReconstructionPosition +
                        kStockConditionalPositionReconstruction.size(),
                    kConditionalCyclopeanOriginCorrection.begin(),
                    kConditionalCyclopeanOriginCorrection.end());
                words.erase(
                    words.begin() + *eyeLocalPosition,
                    words.begin() + *eyeLocalPosition +
                        kStockEyeLocalIndex.size());
                words.insert(
                    words.begin() + *eyeLocalPosition,
                    kPackedEyeLocalIndex.begin(),
                    kPackedEyeLocalIndex.end());
                words.erase(
                    words.begin() + *eyeMatrixPosition,
                    words.begin() + *eyeMatrixPosition +
                        kStockEyeMatrixOffset.size());
                words.insert(
                    words.begin() + *eyeMatrixPosition,
                    kPackedEyeMatrixOffset.begin(),
                    kPackedEyeMatrixOffset.end());
            }
            if (words.size() >
                (std::numeric_limits<std::uint32_t>::max)()) {
                return false;
            }
            words[1] = static_cast<std::uint32_t>(words.size());

            const auto newShaderSize = words.size() * sizeof(std::uint32_t);
            const auto oldShaderSize = static_cast<std::size_t>(
                shaderChunk.size);
            const auto fixedContainerSize =
                stockBytecode.size() - oldShaderSize;
            if (newShaderSize >
                (std::numeric_limits<std::size_t>::max)() -
                    fixedContainerSize) {
                return false;
            }
            const auto newContainerSize = fixedContainerSize + newShaderSize;
            if (newContainerSize >
                (std::numeric_limits<std::uint32_t>::max)()) {
                return false;
            }
            const auto oldShaderEnd = shaderPayloadOffset + shaderChunk.size;
            std::vector<std::byte> candidate;
            candidate.reserve(newContainerSize);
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

            if (candidate.size() != newContainerSize ||
                !writeU32(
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
                std::size_t adjustedOffset{};
                if (newShaderSize >= oldShaderSize) {
                    const auto growth = newShaderSize - oldShaderSize;
                    if (chunks[index].offset >
                        (std::numeric_limits<std::uint32_t>::max)() - growth) {
                        return false;
                    }
                    adjustedOffset = chunks[index].offset + growth;
                } else {
                    const auto shrink = oldShaderSize - newShaderSize;
                    if (chunks[index].offset < shrink) {
                        return false;
                    }
                    adjustedOffset = chunks[index].offset - shrink;
                }
                if (!writeU32(
                        candidate,
                        kChunkOffsetsOffset +
                            index * sizeof(std::uint32_t),
                        static_cast<std::uint32_t>(adjustedOffset))) {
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

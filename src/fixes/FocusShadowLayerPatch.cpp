#include "fixes/FocusShadowLayerPatch.h"

#include "fixes/DxbcChecksum.h"

#include <array>
#include <cstring>

namespace gpfix::fixes
{
    namespace
    {
        // Exact operand used by all three stock layer reads:
        //
        //   ftou r0.w, cb2[11].y
        //   mov  r3.z, cb2[11].y
        //   mov  r4.z, cb2[11].y
        //
        // Runtime capture proves cb8[0].x is 1.0 for this packed-stereo pass.
        // Replacing the source operand, rather than only the sample coordinate,
        // keeps the per-layer fade parameters and both shadow comparisons on
        // the same controlled layer-one A/B contract.
        constexpr std::array<std::uint32_t, 3> kStockLayerOperand{
            0x0020801Au,
            0x00000002u,
            0x0000000Bu,
        };
        constexpr std::array<std::uint32_t, 3> kLayerOneOperand{
            0x0020800Au,
            0x00000008u,
            0x00000000u,
        };
        constexpr std::size_t kExpectedLayerOperandCount = 3;
    }

    bool patchStockFocusShadowArrayLayer(
        const std::span<const std::byte> stockBytecode,
        std::vector<std::byte>& patchedBytecode) noexcept
    {
        patchedBytecode.clear();
        try {
            constexpr auto operandBytes =
                kStockLayerOperand.size() * sizeof(std::uint32_t);
            if (stockBytecode.size() < operandBytes) {
                return false;
            }

            std::array<std::size_t, kExpectedLayerOperandCount> matches{};
            std::size_t matchCount{};
            for (std::size_t offset = 0;
                 offset <= stockBytecode.size() - operandBytes;
                 offset += sizeof(std::uint32_t)) {
                if (std::memcmp(
                        stockBytecode.data() + offset,
                        kStockLayerOperand.data(),
                        operandBytes) != 0) {
                    continue;
                }
                if (matchCount == matches.size()) {
                    return false;
                }
                matches[matchCount++] = offset;
            }
            if (matchCount != matches.size()) {
                return false;
            }

            auto candidate = std::vector<std::byte>{
                stockBytecode.begin(),
                stockBytecode.end(),
            };
            for (const auto offset : matches) {
                std::memcpy(
                    candidate.data() + offset,
                    kLayerOneOperand.data(),
                    operandBytes);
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

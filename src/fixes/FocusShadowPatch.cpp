#include "fixes/FocusShadowPatch.h"

#include "fixes/DxbcChecksum.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <optional>

namespace gpfix::fixes
{
    namespace
    {
        // Exact stock sequence:
        //
        //   ge r1.y, 0.01, r0.z
        //   if_nz r1.y
        //     mul r2.y, r0.z, 100.0
        //
        // The captured b12[40..47] alternate matrices are NaN for both eyes.
        // Replacing only 0.01 with -1.0 keeps this non-negative reverse-depth
        // input on the finite regular b12[32..39] reconstruction path.
        constexpr std::array<std::uint32_t, 15> kStockNearDepthBranch{
            0x0700001Du,
            0x00100022u,
            0x00000001u,
            0x00004001u,
            0x3C23D70Au,
            0x0010002Au,
            0x00000000u,
            0x0304001Fu,
            0x0010001Au,
            0x00000001u,
            0x07000038u,
            0x00100022u,
            0x00000002u,
            0x0010002Au,
            0x00000000u,
        };
        constexpr std::size_t kThresholdWordIndex = 4;
        constexpr std::uint32_t kDisabledThreshold = 0xBF800000u;

        [[nodiscard]] std::optional<std::size_t> findUniqueBranch(
            std::span<const std::byte> bytecode) noexcept
        {
            const auto* sequence = reinterpret_cast<const std::byte*>(
                kStockNearDepthBranch.data());
            constexpr auto sequenceSize =
                kStockNearDepthBranch.size() * sizeof(std::uint32_t);
            std::optional<std::size_t> match;
            if (bytecode.size() < sequenceSize) {
                return match;
            }
            for (std::size_t offset = 0;
                 offset <= bytecode.size() - sequenceSize;
                 offset += sizeof(std::uint32_t)) {
                if (std::memcmp(
                        bytecode.data() + offset,
                        sequence,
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
    }

    bool patchStockFocusShadowNearDepthReconstruction(
        std::span<const std::byte> stockBytecode,
        std::vector<std::byte>& patchedBytecode) noexcept
    {
        patchedBytecode.clear();
        try {
            const auto match = findUniqueBranch(stockBytecode);
            if (!match) {
                return false;
            }

            auto candidate = std::vector<std::byte>{
                stockBytecode.begin(),
                stockBytecode.end(),
            };
            const auto thresholdOffset = *match +
                kThresholdWordIndex * sizeof(std::uint32_t);
            std::memcpy(
                candidate.data() + thresholdOffset,
                &kDisabledThreshold,
                sizeof(kDisabledThreshold));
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

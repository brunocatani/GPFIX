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
        // Exact instruction sequence from the stock focus-shadow DFLight PS:
        //
        //   imul r0.y, v1.x, 12
        //   imad r0.zw, v1.x, (0, 0, 12, 12), (0, 0, 1, 2)
        //
        // The pass owns one shared light-space camera and samples one shadow
        // array layer. The duplicated second-eye projection block is therefore
        // not a second shadow camera. Zeroing only these three stride literals
        // makes both eyes address the projection for that shared camera while
        // leaving per-eye world-position reconstruction intact.
        constexpr std::array<std::uint32_t, 23> kStockEyeIndexedProjection{
            0x08000026u,
            0x0000D000u,
            0x00100022u,
            0x00000000u,
            0x0010100Au,
            0x00000001u,
            0x00004001u,
            0x0000000Cu,
            0x0F000023u,
            0x001000C2u,
            0x00000000u,
            0x00101006u,
            0x00000001u,
            0x00004002u,
            0x00000000u,
            0x00000000u,
            0x0000000Cu,
            0x0000000Cu,
            0x00004002u,
            0x00000000u,
            0x00000000u,
            0x00000001u,
            0x00000002u,
        };
        constexpr std::array<std::size_t, 3> kEyeStrideLiteralIndices{
            7,
            16,
            17,
        };

        [[nodiscard]] std::optional<std::size_t> findUniqueProjection(
            std::span<const std::byte> bytecode) noexcept
        {
            const auto* sequence = reinterpret_cast<const std::byte*>(
                kStockEyeIndexedProjection.data());
            constexpr auto sequenceSize =
                kStockEyeIndexedProjection.size() * sizeof(std::uint32_t);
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

    bool patchStockFocusShadowSharedLightProjection(
        std::span<const std::byte> stockBytecode,
        std::vector<std::byte>& patchedBytecode) noexcept
    {
        patchedBytecode.clear();
        try {
            const auto match = findUniqueProjection(stockBytecode);
            if (!match) {
                return false;
            }

            auto candidate = std::vector<std::byte>{
                stockBytecode.begin(),
                stockBytecode.end(),
            };
            constexpr std::uint32_t sharedCameraStride{};
            for (const auto index : kEyeStrideLiteralIndices) {
                const auto offset = *match + index * sizeof(std::uint32_t);
                std::memcpy(
                    candidate.data() + offset,
                    &sharedCameraStride,
                    sizeof(sharedCameraStride));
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

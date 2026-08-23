#pragma once

#include "diagnostics/ShaderCatalog.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace gpfix::fixes
{
    enum class ReflectionCompositeRuntimeMode : std::uint8_t
    {
        correctedComposite,
        rawSslrIsolation,
        rawCubemapIsolation,
        rawStockCubemapIsolation,
    };

    enum class ReflectionCompositeReplacement : std::uint8_t
    {
        none,
        surfaceAnchoredCubemap,
        rawSslrIsolation,
        rawCubemapIsolation,
        rawStockCubemapIsolation,
    };

    struct ReflectionCompositeBytecodeSelection
    {
        const void* data{};
        std::size_t size{};
        ReflectionCompositeReplacement replacement{
            ReflectionCompositeReplacement::none
        };
        bool replacementReady{};

        [[nodiscard]] bool targeted() const noexcept
        {
            return replacement != ReflectionCompositeReplacement::none;
        }

        [[nodiscard]] bool replaced() const noexcept
        {
            return targeted() && replacementReady;
        }
    };

    struct ReflectionCompositeIdentity
    {
        std::size_t bytecodeSize{};
        std::uint64_t hash{};
        std::array<std::uint32_t, 4> checksum{};
    };

    inline constexpr std::array<ReflectionCompositeIdentity, 4>
        kStockReflectionCompositeIdentities{
            ReflectionCompositeIdentity{
                9348,
                0x59FAED17411F08C7ull,
                {
                    0xAFC6ED93u,
                    0xD2B2CB41u,
                    0x992E9690u,
                    0x25CE4F5Au,
                },
            },
            ReflectionCompositeIdentity{
                9564,
                0x0903D20AD75EBB0Eull,
                {
                    0xBA70684Du,
                    0xE798547Du,
                    0x5F19B329u,
                    0x78F9CD7Du,
                },
            },
            ReflectionCompositeIdentity{
                11100,
                0x81247323F5EF60D3ull,
                {
                    0x919483EBu,
                    0x92EE08ABu,
                    0x905948FCu,
                    0xC5BE5B94u,
                },
            },
            ReflectionCompositeIdentity{
                11316,
                0x29D9E8483ACB1988ull,
                {
                    0x7BDA24FCu,
                    0x6003ADBDu,
                    0x9EFC21E2u,
                    0x9F2EAD45u,
                },
            },
        };

    [[nodiscard]] inline bool isStockReflectionCompositePixel(
        const diagnostics::ShaderIdentity& identity) noexcept
    {
        if (!identity.hasDxbcHeader) {
            return false;
        }
        for (const auto& stock : kStockReflectionCompositeIdentities) {
            if (identity.bytecodeSize == stock.bytecodeSize &&
                identity.hash == stock.hash &&
                identity.dxbcChecksum == stock.checksum) {
                return true;
            }
        }
        return false;
    }

    [[nodiscard]] ReflectionCompositeBytecodeSelection
        selectReflectionCompositePixelShader(
            const void* bytecode,
            std::size_t bytecodeLength,
            ReflectionCompositeRuntimeMode mode,
            std::vector<std::byte>& patchStorage) noexcept;
}

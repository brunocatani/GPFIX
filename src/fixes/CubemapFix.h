#pragma once

#include "diagnostics/ShaderCatalog.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace gpfix::fixes
{
    enum class CubemapShaderReplacement : std::uint8_t
    {
        none,
        sharedProjectionDiagnostic,
    };

    struct CubemapShaderBytecodeSelection
    {
        const void* data{};
        std::size_t size{};
        CubemapShaderReplacement replacement{
            CubemapShaderReplacement::none
        };
        bool useReplacement{};

        [[nodiscard]] bool targeted() const noexcept
        {
            return replacement != CubemapShaderReplacement::none;
        }

        [[nodiscard]] bool replaced() const noexcept
        {
            return targeted() && useReplacement;
        }
    };

    [[nodiscard]] inline bool isStockActiveCubemapCompositePixel(
        const diagnostics::ShaderIdentity& identity) noexcept
    {
        return identity.hasDxbcHeader && identity.bytecodeSize == 9564 &&
            identity.hash == 0x0903D20AD75EBB0Eull &&
            identity.dxbcChecksum ==
                std::array<std::uint32_t, 4>{
                    0xBA70684Du,
                    0xE798547Du,
                    0x5F19B329u,
                    0x78F9CD7Du,
                };
    }

    [[nodiscard]] CubemapShaderBytecodeSelection selectCubemapPixelShader(
        const void* bytecode,
        std::size_t bytecodeLength,
        std::vector<std::byte>& patchStorage) noexcept;
}

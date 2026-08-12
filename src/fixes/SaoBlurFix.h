#pragma once

#include "diagnostics/ShaderCatalog.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace gpfix::fixes
{
    struct ShaderBytecodeSelection
    {
        const void* data{};
        std::size_t size{};
        bool replaced{};
    };

    [[nodiscard]] inline bool isStockSaoBlurH(
        const diagnostics::ShaderIdentity& identity) noexcept
    {
        constexpr std::uint64_t stockHash = 0x5186B7FAB41E51CEull;
        constexpr std::uint64_t stockSize = 2324;
        constexpr std::array<std::uint32_t, 4> stockChecksum{
            0x41398F0Au,
            0x77BA0310u,
            0xAF299CBCu,
            0xE9D4C63Cu,
        };
        return identity.hasDxbcHeader && identity.hash == stockHash &&
            identity.bytecodeSize == stockSize &&
            identity.dxbcChecksum == stockChecksum;
    }
    [[nodiscard]] ShaderBytecodeSelection selectSaoBlurH(
        const void* bytecode,
        std::size_t bytecodeLength) noexcept;
}

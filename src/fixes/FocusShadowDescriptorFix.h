#pragma once

#include <cstdint>

namespace gpfix::fixes
{
    inline constexpr std::uint32_t kFocusShadowPacketBypassBit = 0x100u;

    [[nodiscard]] constexpr std::uint32_t correctedFocusShadowDescriptor(
        const std::uint32_t descriptor) noexcept
    {
        return descriptor & ~kFocusShadowPacketBypassBit;
    }

    struct FocusShadowDescriptorFixSnapshot final
    {
        bool installed{};
        bool identityVerified{};
        bool protectionRestored{};
        std::uintptr_t patchAddress{};
    };

    [[nodiscard]] bool installFocusShadowDescriptorFix() noexcept;
    [[nodiscard]] FocusShadowDescriptorFixSnapshot
    focusShadowDescriptorFixSnapshot() noexcept;
}

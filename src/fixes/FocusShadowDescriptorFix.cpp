#include "PCH.h"

#include "fixes/FocusShadowDescriptorFix.h"
#include "support/Logger.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>

namespace gpfix::fixes
{
    namespace
    {
        // Fallout4VR.exe 1.2.72.0, FUN_142846D60 focus-pass loop:
        //   0x142847F07  OR  EBX, 0x50202
        //   0x142847F12  BTS EBX, 8
        // The BTS adds descriptor bit 0x100 only to the focus-shadow pass.
        // BSDFLightShader::vfunction3/vfunction4 both gate the complete
        // directional shadow packet on (descriptor & 0x140) == 0. Replacing
        // BTS with the same-width BTR preserves the instruction boundary and
        // guarantees that only the bypass bit is cleared before pass lookup.
        constexpr std::uintptr_t kFocusShadowBypassInstructionRva =
            0x2847F12;
        constexpr std::array<std::uint8_t, 4>
            kStockFocusShadowBypassInstruction{
                0x0F, 0xBA, 0xEB, 0x08
            };
        constexpr std::array<std::uint8_t, 4>
            kCorrectedFocusShadowBypassInstruction{
                0x0F, 0xBA, 0xF3, 0x08
            };
        constexpr std::size_t kModRmByteOffset = 2;

        std::atomic_bool installed{};
        std::atomic_bool identityVerified{};
        std::atomic_bool protectionRestored{};
        std::atomic_uintptr_t patchAddress{};

        [[nodiscard]] bool executableRange(
            const void* address,
            const std::size_t size) noexcept
        {
            if (!address || size == 0) {
                return false;
            }
            MEMORY_BASIC_INFORMATION information{};
            if (VirtualQuery(address, &information, sizeof(information)) !=
                    sizeof(information) ||
                information.State != MEM_COMMIT ||
                (information.Protect & (PAGE_GUARD | PAGE_NOACCESS)) != 0) {
                return false;
            }
            constexpr DWORD kExecutableProtection =
                PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE |
                PAGE_EXECUTE_WRITECOPY;
            if ((information.Protect & kExecutableProtection) == 0) {
                return false;
            }
            const auto begin = reinterpret_cast<std::uintptr_t>(address);
            const auto regionBegin =
                reinterpret_cast<std::uintptr_t>(information.BaseAddress);
            return begin >= regionBegin &&
                begin <= std::numeric_limits<std::uintptr_t>::max() - size &&
                regionBegin <=
                    std::numeric_limits<std::uintptr_t>::max() -
                        information.RegionSize &&
                begin + size <= regionBegin + information.RegionSize;
        }

        [[nodiscard]] bool restoreStockInstruction(
            std::uint8_t* target,
            const DWORD writableProtection) noexcept
        {
            std::memcpy(
                target,
                kStockFocusShadowBypassInstruction.data(),
                kStockFocusShadowBypassInstruction.size());
            FlushInstructionCache(
                GetCurrentProcess(),
                target,
                kStockFocusShadowBypassInstruction.size());
            DWORD ignored{};
            return VirtualProtect(
                       target,
                       kStockFocusShadowBypassInstruction.size(),
                       writableProtection,
                       &ignored) != FALSE;
        }
    }

    bool installFocusShadowDescriptorFix() noexcept
    {
        if (installed.load(std::memory_order_acquire)) {
            return identityVerified.load(std::memory_order_acquire) &&
                protectionRestored.load(std::memory_order_acquire);
        }
        if (!REL::Module::IsVR() ||
            REL::Module::get().version() != F4SE::RUNTIME_VR_1_2_72) {
            logging::critical(
                "Focus-shadow descriptor correction rejected a non-FO4VR-1.2.72 runtime.");
            return false;
        }

        const auto moduleBase = REL::Module::get().base();
        if (moduleBase == 0 ||
            moduleBase >
                std::numeric_limits<std::uintptr_t>::max() -
                    kFocusShadowBypassInstructionRva) {
            logging::critical(
                "Focus-shadow descriptor correction rejected an invalid module base.");
            return false;
        }
        auto* target = reinterpret_cast<std::uint8_t*>(
            moduleBase + kFocusShadowBypassInstructionRva);
        if (!executableRange(
                target,
                kStockFocusShadowBypassInstruction.size()) ||
            std::memcmp(
                target,
                kStockFocusShadowBypassInstruction.data(),
                kStockFocusShadowBypassInstruction.size()) != 0) {
            logging::critical(
                "Focus-shadow descriptor correction exact instruction identity failed at 0x{:X}.",
                reinterpret_cast<std::uintptr_t>(target));
            return false;
        }
        identityVerified.store(true, std::memory_order_release);

        DWORD stockProtection{};
        if (!VirtualProtect(
                target,
                kStockFocusShadowBypassInstruction.size(),
                PAGE_EXECUTE_READWRITE,
                &stockProtection)) {
            logging::critical(
                "Focus-shadow descriptor correction could not acquire writable code protection.");
            return false;
        }

        target[kModRmByteOffset] =
            kCorrectedFocusShadowBypassInstruction[kModRmByteOffset];
        FlushInstructionCache(
            GetCurrentProcess(),
            target,
            kCorrectedFocusShadowBypassInstruction.size());

        DWORD ignored{};
        const auto restored = VirtualProtect(
            target,
            kCorrectedFocusShadowBypassInstruction.size(),
            stockProtection,
            &ignored);
        if (!restored ||
            std::memcmp(
                target,
                kCorrectedFocusShadowBypassInstruction.data(),
                kCorrectedFocusShadowBypassInstruction.size()) != 0) {
            if (restored) {
                DWORD rollbackProtection{};
                if (VirtualProtect(
                        target,
                        kStockFocusShadowBypassInstruction.size(),
                        PAGE_EXECUTE_READWRITE,
                        &rollbackProtection)) {
                    (void)restoreStockInstruction(
                        target,
                        rollbackProtection);
                }
            } else {
                (void)restoreStockInstruction(target, stockProtection);
            }
            protectionRestored.store(false, std::memory_order_release);
            logging::critical(
                "Focus-shadow descriptor correction failed verification and restored the stock BTS instruction.");
            return false;
        }

        patchAddress.store(
            reinterpret_cast<std::uintptr_t>(target),
            std::memory_order_release);
        protectionRestored.store(true, std::memory_order_release);
        installed.store(true, std::memory_order_release);
        logging::info(
            "Installed exact Fallout4VR focus-shadow descriptor correction at 0x{:X}: BTS EBX,8 -> BTR EBX,8 (0x50302 -> 0x50202 base descriptor).",
            reinterpret_cast<std::uintptr_t>(target));
        return true;
    }

    FocusShadowDescriptorFixSnapshot
    focusShadowDescriptorFixSnapshot() noexcept
    {
        return FocusShadowDescriptorFixSnapshot{
            .installed = installed.load(std::memory_order_acquire),
            .identityVerified =
                identityVerified.load(std::memory_order_acquire),
            .protectionRestored =
                protectionRestored.load(std::memory_order_acquire),
            .patchAddress = patchAddress.load(std::memory_order_acquire)
        };
    }
}

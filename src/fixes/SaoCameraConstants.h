#pragma once

#include <cstdint>

struct ID3D11Buffer;
struct ID3D11DeviceContext;

namespace gpfix::fixes
{
    struct SaoCameraConstantsSnapshot final
    {
        bool hookInstalled{};
        std::uint64_t captures{};
        std::uint64_t rejectedCaptures{};
        std::uint64_t bindings{};
        std::uint64_t fallbacks{};
    };

    // Installs while the D3D11 boundary already owns the MinHook session.
    // The exact SAO vfunction10 receives the camera that produced the active
    // depth/projection data, so its world rotation is the only accepted
    // source for world-anchored raw AO.
    [[nodiscard]] bool installSaoCameraCapture() noexcept;

    // Supplies the latest exact SAO-camera rotation at private CS b1 around
    // only the raw-AO dispatch. The previous CS binding is always restored.
    class ScopedSaoCameraConstants final
    {
    public:
        ScopedSaoCameraConstants(
            ID3D11DeviceContext* context,
            bool enabled) noexcept;
        ~ScopedSaoCameraConstants() noexcept;

        ScopedSaoCameraConstants(const ScopedSaoCameraConstants&) = delete;
        ScopedSaoCameraConstants& operator=(
            const ScopedSaoCameraConstants&) = delete;
        ScopedSaoCameraConstants(ScopedSaoCameraConstants&&) = delete;
        ScopedSaoCameraConstants& operator=(
            ScopedSaoCameraConstants&&) = delete;

    private:
        ID3D11DeviceContext* context_{};
        ID3D11Buffer* original_{};
        bool applied_{};
    };

    [[nodiscard]] SaoCameraConstantsSnapshot
        saoCameraConstantsSnapshot() noexcept;
}

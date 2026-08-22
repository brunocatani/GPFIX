#pragma once

struct ID3D11Buffer;
struct ID3D11DeviceContext;

namespace gpfix::fixes
{
    // Supplies the current scene-camera rotation to the exact raw-SAO
    // dispatch at CS b1. The prior CS binding is restored after Dispatch.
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
}

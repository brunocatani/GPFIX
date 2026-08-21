#pragma once

#include <d3d11.h>
#include <wrl/client.h>

#include <array>
namespace gpfix::fixes
{
    [[nodiscard]] bool initializeSslrWorldRadiance(
        ID3D11Device* device,
        ID3D11DeviceContext* context) noexcept;

    // Bind GPFIX-owned world radiance only around the exact custom SSLR draw.
    // The scope retains all overwritten PS state and captures the current
    // reflection-free color, receiver depth, output target, and camera
    // constants for both the directional cube and the surface-attached
    // reflection history transaction.
    class ScopedSslrWorldRadianceDraw final
    {
    public:
        ScopedSslrWorldRadianceDraw(
            ID3D11DeviceContext* context,
            bool exactSslrRaytrace) noexcept;
        ~ScopedSslrWorldRadianceDraw();

        ScopedSslrWorldRadianceDraw(
            const ScopedSslrWorldRadianceDraw&) = delete;
        ScopedSslrWorldRadianceDraw& operator=(
            const ScopedSslrWorldRadianceDraw&) = delete;

        void finish() noexcept;

    private:
        void restorePixelState() noexcept;

        ID3D11DeviceContext* context_{};
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> sourceDepth_;
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> receiverDepth_;
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> sourceRadiance_;
        Microsoft::WRL::ComPtr<ID3D11Buffer> sceneConstants_;
        Microsoft::WRL::ComPtr<ID3D11RenderTargetView> raytraceTarget_;
        std::array<ID3D11ShaderResourceView*, 5> previousResources_{};
        std::array<ID3D11SamplerState*, 2> previousSamplers_{};
        ID3D11Buffer* previousConstants_{};
        ID3D11Buffer* previousHistoryCamera_{};
        bool active_{};
        bool restored_{};
    };
}

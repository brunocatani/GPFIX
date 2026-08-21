#pragma once

struct ID3D11DeviceContext;
struct ID3D11SamplerState;
struct ID3D11ShaderResourceView;

namespace gpfix::fixes
{
    // The far-water shader does not bind the scene color and depth resources
    // required by the corrected water-surface ray. This scope supplies them
    // only for an exact corrected far-water draw and restores every slot.
    class ScopedFarWaterReflectionResources final
    {
    public:
        ScopedFarWaterReflectionResources(
            ID3D11DeviceContext* context,
            bool enabled) noexcept;
        ~ScopedFarWaterReflectionResources() noexcept;

        ScopedFarWaterReflectionResources(
            const ScopedFarWaterReflectionResources&) = delete;
        ScopedFarWaterReflectionResources& operator=(
            const ScopedFarWaterReflectionResources&) = delete;
        ScopedFarWaterReflectionResources(
            ScopedFarWaterReflectionResources&&) = delete;
        ScopedFarWaterReflectionResources& operator=(
            ScopedFarWaterReflectionResources&&) = delete;

    private:
        ID3D11DeviceContext* context_{};
        ID3D11ShaderResourceView* originalColor_{};
        ID3D11ShaderResourceView* originalDepth_{};
        ID3D11SamplerState* originalSampler_{};
        bool applied_{};
    };
}

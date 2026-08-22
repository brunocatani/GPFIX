#pragma once

#include <cstdint>

struct ID3D11Buffer;
struct ID3D11DeviceContext;

namespace gpfix::fixes
{
    struct SaoTemporalReprojectionSnapshot final
    {
        bool hookInstalled{};
        std::uint64_t frameCaptures{};
        std::uint64_t rejectedCaptures{};
        std::uint64_t bindings{};
        std::uint64_t fallbacks{};
    };

    [[nodiscard]] bool installSaoTemporalReprojectionCapture() noexcept;

    // Binds the exact current-to-previous SAO-camera transform only around
    // raw AO. The shader uses it to reproject existing t2 AO/depth history;
    // the current-frame five-sample estimator is unchanged.
    class ScopedSaoTemporalReprojection final
    {
    public:
        ScopedSaoTemporalReprojection(
            ID3D11DeviceContext* context,
            bool enabled) noexcept;
        ~ScopedSaoTemporalReprojection() noexcept;

        ScopedSaoTemporalReprojection(
            const ScopedSaoTemporalReprojection&) = delete;
        ScopedSaoTemporalReprojection& operator=(
            const ScopedSaoTemporalReprojection&) = delete;
        ScopedSaoTemporalReprojection(
            ScopedSaoTemporalReprojection&&) = delete;
        ScopedSaoTemporalReprojection& operator=(
            ScopedSaoTemporalReprojection&&) = delete;

    private:
        ID3D11DeviceContext* context_{};
        ID3D11Buffer* original_{};
        bool applied_{};
    };

    [[nodiscard]] SaoTemporalReprojectionSnapshot
        saoTemporalReprojectionSnapshot() noexcept;
}

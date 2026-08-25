#pragma once

#include <d3d11.h>

#include <cstdint>

namespace gpfix::fixes
{
    struct GtaoPipelineSnapshot final
    {
        bool cameraQualified{};
        bool resourcesReady{};
        std::uint64_t cameraFrames{};
        std::uint64_t executions{};
        std::uint64_t fallbacks{};
        std::uint64_t resourceRebuilds{};
    };

    // Observe the exact FO4VR scene-camera constant buffer while a verified
    // world image-space shader owns PS b12. Future Map/Unmap callbacks then
    // copy its shader-visible two-eye matrices without reading engine memory.
    void observeGtaoCameraBinding(ID3D11DeviceContext* context) noexcept;

    void observeGtaoMap(
        ID3D11Resource* resource,
        UINT subresource,
        D3D11_MAP mapType,
        const D3D11_MAPPED_SUBRESOURCE& mapped) noexcept;

    void observeGtaoUnmap(
        ID3D11Resource* resource,
        UINT subresource) noexcept;

    // Replaces only the exact raw-AO dispatch. All inputs are acquired from
    // the live engine contract. A false return requires the caller to execute
    // corrected Bethesda SAO for this frame.
    [[nodiscard]] bool executeStandaloneGtao(
        ID3D11DeviceContext* context,
        UINT engineDispatchX,
        UINT engineDispatchY,
        UINT engineDispatchZ) noexcept;

    [[nodiscard]] GtaoPipelineSnapshot gtaoPipelineSnapshot() noexcept;
}

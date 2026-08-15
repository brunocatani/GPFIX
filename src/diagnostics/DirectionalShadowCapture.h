#pragma once

#include "diagnostics/ShaderCatalog.h"

#include <array>
#include <cstddef>
#include <cstdint>

struct ID3D11DeviceContext;

namespace gpfix::diagnostics
{
    inline constexpr std::size_t kDirectionalShadowDFLightRegisterCount = 46;
    inline constexpr std::size_t kDirectionalShadowStereoRegisterCount = 1;
    // The exact consumer declares 51 camera rows. FO4VR normally binds the
    // shared 85-row camera allocation, so retain that complete allocation when
    // available while requiring only the shader-visible prefix.
    inline constexpr std::size_t kDirectionalShadowCameraRegisterCount = 85;
    inline constexpr std::size_t kDirectionalShadowCaptureFrameCount = 48;
    inline constexpr std::size_t kDirectionalShadowViewportCount = 4;

    using DirectionalShadowRegister = std::array<float, 4>;

    struct DirectionalShadowIdentity
    {
        std::size_t bytecodeSize{};
        std::uint64_t hash{};
        std::array<std::uint32_t, 4> checksum{};
    };

    inline constexpr DirectionalShadowIdentity
        kStockDirectionalShadowIdentity{
            26152,
            0xB090D8E6E0DAC43Full,
            {
                0x87072812u,
                0x0C11A5D2u,
                0x37430F82u,
                0x4846C851u,
            },
        };

    [[nodiscard]] inline bool isStockDirectionalShadowPixel(
        const ShaderIdentity& identity) noexcept
    {
        return identity.hasDxbcHeader &&
            identity.bytecodeSize ==
                kStockDirectionalShadowIdentity.bytecodeSize &&
            identity.hash == kStockDirectionalShadowIdentity.hash &&
            identity.dxbcChecksum ==
                kStockDirectionalShadowIdentity.checksum;
    }

    struct DirectionalShadowViewport
    {
        float x{};
        float y{};
        float width{};
        float height{};
        float minDepth{};
        float maxDepth{};
    };

    struct DirectionalShadowResourceBinding
    {
        bool present{};
        std::uint32_t viewFormat{};
        std::uint32_t viewDimension{};
        std::uint32_t mostDetailedMip{};
        std::uint32_t mipLevels{};
        std::uint32_t firstArraySlice{};
        std::uint32_t viewArraySize{};
        std::uint32_t resourceFormat{};
        std::uint32_t width{};
        std::uint32_t height{};
        std::uint32_t resourceArraySize{};
    };

    struct DirectionalShadowCaptureFrame
    {
        bool valid{};
        std::uint64_t elapsedMilliseconds{};
        std::size_t dflightRegisterCount{};
        std::size_t stereoRegisterCount{};
        std::size_t cameraRegisterCount{};
        std::size_t viewportCount{};
        std::array<DirectionalShadowViewport,
            kDirectionalShadowViewportCount>
            viewports{};
        DirectionalShadowResourceBinding sceneDepth{};
        DirectionalShadowResourceBinding shadowMap{};
        std::array<DirectionalShadowRegister,
            kDirectionalShadowDFLightRegisterCount>
            dflight{};
        std::array<DirectionalShadowRegister,
            kDirectionalShadowStereoRegisterCount>
            stereo{};
        std::array<DirectionalShadowRegister,
            kDirectionalShadowCameraRegisterCount>
            camera{};
    };

    struct DirectionalShadowCaptureSnapshot
    {
        bool armed{};
        bool copyIssued{};
        bool complete{};
        bool failed{};
        bool valid{};
        std::uint64_t attempts{};
        std::uint64_t pendingMaps{};
        std::uint32_t result{};
        std::size_t frameCount{};
        std::array<DirectionalShadowCaptureFrame,
            kDirectionalShadowCaptureFrameCount>
            frames{};
    };

    // Called only for a draw using the complete stock directional-shadow
    // identity. Copies are asynchronous, bounded, and polled without blocking
    // the render thread. The initial delay and 500 ms sample cadence span a
    // controlled toward-sun / away-from-sun headset sweep.
    [[nodiscard]] bool directionalShadowCaptureNeedsDraw() noexcept;
    void advanceDirectionalShadowCapture(
        ID3D11DeviceContext* context) noexcept;
    [[nodiscard]] DirectionalShadowCaptureSnapshot
        directionalShadowCaptureSnapshot() noexcept;
}

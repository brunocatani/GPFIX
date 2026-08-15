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
            9388,
            0x2BF99E4AE72E5F31ull,
            {
                0xEE23B97Eu,
                0x314D542Du,
                0xE122666Du,
                0xC065151Fu,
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
        // Counts calls from the exact-identity draw hook. A non-zero value is
        // therefore execution proof, not merely CreatePixelShader acceptance.
        std::uint64_t targetExecutions{};
        std::uint64_t pendingMaps{};
        std::uint32_t result{};
        std::size_t frameCount{};
        std::array<DirectionalShadowCaptureFrame,
            kDirectionalShadowCaptureFrameCount>
            frames{};
    };

    // Called only for a draw using the complete stock identity of the active
    // directional-light consumer. Copies are asynchronous, bounded, and
    // polled without blocking the render thread. The initial delay and 500 ms
    // sample cadence span a controlled toward-sun / away-from-sun headset
    // sweep.
    [[nodiscard]] bool directionalShadowCaptureNeedsDraw() noexcept;
    void advanceDirectionalShadowCapture(
        ID3D11DeviceContext* context) noexcept;
    [[nodiscard]] DirectionalShadowCaptureSnapshot
        directionalShadowCaptureSnapshot() noexcept;
}

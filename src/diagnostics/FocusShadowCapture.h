#pragma once

#include "diagnostics/ShaderCatalog.h"

#include <array>
#include <cstddef>
#include <cstdint>

struct ID3D11DeviceContext;

namespace gpfix::diagnostics
{
    inline constexpr std::size_t kFocusShadowDFLightRegisterCount = 46;
    inline constexpr std::size_t kFocusShadowStereoRegisterCount = 1;
    // The exact shader declares only the first 48 rows, but FO4VR binds an
    // 85-row native camera allocation. Rows 59/60 are the two live eye
    // origins, so the temporal audit retains the complete allocation.
    inline constexpr std::size_t kFocusShadowCameraRegisterCount = 85;
    inline constexpr std::size_t kFocusShadowCaptureFrameCount = 12;

    using FocusShadowRegister = std::array<float, 4>;

    struct FocusShadowResourceBinding
    {
        bool present{};
        std::uint32_t ordinal{};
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

    struct FocusShadowIdentity
    {
        std::size_t bytecodeSize{};
        std::uint64_t hash{};
        std::array<std::uint32_t, 4> checksum{};
    };

    // Both focus-shadow DFLight descriptor aliases in Shaders012_VR.fxp own
    // this exact bytecode. Matching the complete identity keeps the capture
    // isolated from the other DFLight permutations.
    inline constexpr FocusShadowIdentity kStockFocusShadowIdentity{
        19504,
        0xF4EBA56324D74051ull,
        {
            0x6C19C7D4u,
            0xFF8FE5A6u,
            0x94E7B9E2u,
            0xC02418F2u,
        },
    };

    [[nodiscard]] inline bool isStockFocusShadowPixel(
        const ShaderIdentity& identity) noexcept
    {
        return identity.hasDxbcHeader &&
            identity.bytecodeSize == kStockFocusShadowIdentity.bytecodeSize &&
            identity.hash == kStockFocusShadowIdentity.hash &&
            identity.dxbcChecksum == kStockFocusShadowIdentity.checksum;
    }

    struct FocusShadowCaptureFrame
    {
        bool valid{};
        std::uint64_t executionOrdinal{};
        FocusShadowResourceBinding shadowMap{};
        std::array<FocusShadowRegister,
            kFocusShadowDFLightRegisterCount>
            dflight{};
        std::array<FocusShadowRegister,
            kFocusShadowStereoRegisterCount>
            stereo{};
        std::array<FocusShadowRegister,
            kFocusShadowCameraRegisterCount>
            camera{};
    };

    struct FocusShadowCaptureSnapshot
    {
        bool copyIssued{};
        bool complete{};
        bool failed{};
        bool valid{};
        std::uint64_t attempts{};
        std::uint64_t pendingMaps{};
        std::uint32_t result{};
        std::size_t frameCount{};
        std::array<FocusShadowCaptureFrame,
            kFocusShadowCaptureFrameCount>
            frames{};
    };

    // Called only for an executing exact-identity stock focus-shadow pixel
    // shader. It issues a bounded series of asynchronous GPU copies separated
    // in execution time and polls them without blocking the render thread.
    void advanceFocusShadowCapture(ID3D11DeviceContext* context) noexcept;

    [[nodiscard]] FocusShadowCaptureSnapshot
        focusShadowCaptureSnapshot() noexcept;
}

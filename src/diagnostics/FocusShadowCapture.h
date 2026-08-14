#pragma once

#include "diagnostics/ShaderCatalog.h"

#include <array>
#include <cstddef>
#include <cstdint>

struct ID3D11DeviceContext;
struct ID3D11DepthStencilView;
struct ID3D11RenderTargetView;

namespace gpfix::diagnostics
{
    inline constexpr std::size_t kFocusShadowDFLightRegisterCount = 46;
    inline constexpr std::size_t kFocusShadowStereoRegisterCount = 1;
    // The exact shader declares only the first 48 rows, but FO4VR binds an
    // 85-row native camera allocation. Rows 59/60 are the two live eye
    // origins, so the temporal audit retains the complete allocation.
    inline constexpr std::size_t kFocusShadowCameraRegisterCount = 85;
    inline constexpr std::size_t kFocusShadowCaptureFrameCount = 12;
    inline constexpr std::size_t kFocusShadowArraySliceCount = 4;
    inline constexpr std::size_t kFocusShadowTaskTargetPathCount = 24;
    inline constexpr std::size_t kFocusShadowTaskRenderTargetCount = 4;

    using FocusShadowRegister = std::array<float, 4>;

    enum class FocusShadowDrawForm : std::uint8_t
    {
        draw,
        drawIndexed,
        drawInstanced,
        drawIndexedInstanced,
    };

    struct FocusShadowDrawCall
    {
        FocusShadowDrawForm form{ FocusShadowDrawForm::draw };
        std::uint32_t elementCount{};
        std::uint32_t instanceCount{ 1 };
        std::uint32_t startElement{};
        std::int32_t baseVertex{};
        std::uint32_t startInstance{};
    };

    struct FocusShadowVertexShaderBinding
    {
        bool present{};
        ShaderIdentity identity{};
    };

    struct FocusShadowResourceBinding
    {
        bool present{};
        std::uint32_t ordinal{};
        std::uint32_t resourceOrdinal{};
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

    struct FocusShadowDepthTarget
    {
        bool present{};
        std::uint64_t sequence{};
        std::uint64_t bindCount{};
        std::uint64_t drawCount{};
        std::uint64_t lastDrawSequence{};
        std::uint32_t resourceOrdinal{};
        std::uint32_t viewFormat{};
        std::uint32_t viewDimension{};
        std::uint32_t mipSlice{};
        std::uint32_t firstArraySlice{};
        std::uint32_t viewArraySize{};
        std::uint32_t resourceFormat{};
        std::uint32_t width{};
        std::uint32_t height{};
        std::uint32_t resourceArraySize{};
    };

    struct FocusShadowDepthSlice
    {
        bool present{};
        std::uint64_t bindCount{};
        std::uint64_t drawCount{};
        std::uint64_t lastBindSequence{};
        std::uint64_t lastDrawSequence{};
        std::uint64_t producerAtLastBind{};
        std::uint64_t producerAtLastDraw{};
    };

    enum class FocusShadowTaskKind : std::uint8_t
    {
        unknown,
        descriptorBitSet,
        descriptorBitClear,
        shadowMapMode1E,
    };

    struct FocusShadowTaskView
    {
        bool present{};
        std::uint32_t resourceOrdinal{};
        std::uint32_t viewFormat{};
        std::uint32_t viewDimension{};
        std::uint32_t mipSlice{};
        std::uint32_t firstArraySlice{};
        std::uint32_t viewArraySize{};
        std::uint32_t resourceFormat{};
        std::uint32_t width{};
        std::uint32_t height{};
        std::uint32_t resourceArraySize{};
        std::uint32_t sampleCount{};
    };

    struct FocusShadowTaskTargetPath
    {
        FocusShadowTaskKind kind{ FocusShadowTaskKind::unknown };
        std::uint32_t descriptorFlags{};
        std::uint32_t threadId{};
        std::uint32_t renderTargetViewCount{};
        std::uint64_t occurrences{};
        std::uint64_t drawCalls{};
        std::uint64_t firstProducer{};
        std::uint64_t lastProducer{};
        std::uintptr_t firstTaskOwner{};
        std::uintptr_t lastTaskOwner{};
        FocusShadowTaskView depthTarget{};
        std::array<FocusShadowTaskView,
            kFocusShadowTaskRenderTargetCount>
            renderTargets{};
    };

    struct FocusShadowProducerSnapshot
    {
        bool available{};
        bool valid{};
        std::uint64_t captureId{};
        std::uintptr_t shadowEntry{};
        std::uintptr_t focusLight{};
        std::uintptr_t shadowRecord{};
        std::uintptr_t shadowCamera{};
        std::uintptr_t primaryAccumulator{};
        std::uintptr_t secondaryAccumulator{};
        std::array<float, 3> lightBasis0{};
        std::array<float, 3> lightBasis1{};
        std::array<float, 3> currentCameraPosition{};
        std::array<float, 3> lightPositionA{};
        std::array<float, 3> lightPositionB{};
        float lightRange{};
        std::array<float, 3> shadowCameraPosition{};
        std::array<float, 3> shadowEntryPosition{};
        std::array<float, 3> shadowEntryExtent{};
        std::array<FocusShadowRegister, 3> shadowProjection{};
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
        FocusShadowDrawCall draw{};
        FocusShadowVertexShaderBinding vertexShader{};
        FocusShadowResourceBinding sceneDepth{};
        FocusShadowResourceBinding shadowMap{};
        FocusShadowResourceBinding alternateShadowMap{};
        FocusShadowDepthTarget recentDepthTarget{};
        FocusShadowDepthTarget sceneDepthTarget{};
        FocusShadowDepthTarget shadowMapDepthTarget{};
        std::array<FocusShadowDepthSlice,
            kFocusShadowArraySliceCount>
            shadowMapDepthSlices{};
        FocusShadowProducerSnapshot producer{};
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
        bool captureHooksInstalled{};
        std::uint64_t attempts{};
        std::uint64_t pendingMaps{};
        std::uint64_t producerAttempts{};
        std::uint64_t producerCaptures{};
        std::uint64_t focusQueueCalls{};
        std::uint64_t focusTasksRegistered{};
        std::uint64_t focusTasksExecuted{};
        std::uint64_t focusMapPublishCalls{};
        std::uint64_t shadowMapTasksExecuted{};
        std::uint64_t droppedFocusTasks{};
        std::uint64_t droppedTaskTargetPaths{};
        std::uint64_t focusTaskDrawsWithoutTarget{};
        std::uint32_t result{};
        std::size_t frameCount{};
        std::size_t taskTargetPathCount{};
        std::array<FocusShadowCaptureFrame,
            kFocusShadowCaptureFrameCount>
            frames{};
        std::array<FocusShadowTaskTargetPath,
            kFocusShadowTaskTargetPathCount>
            taskTargetPaths{};
    };

    // Called only for an executing exact-identity stock focus-shadow pixel
    // shader. It issues a bounded series of asynchronous GPU copies separated
    // in execution time and polls them without blocking the render thread.
    [[nodiscard]] bool focusShadowCaptureNeedsDrawContract() noexcept;

    void advanceFocusShadowCapture(
        ID3D11DeviceContext* context,
        const FocusShadowDrawCall& draw,
        const FocusShadowVertexShaderBinding& vertexShader) noexcept;

    // Installed only after MinHook ownership is established for the D3D11
    // boundary. The target RVA and entry bytes are exact Fallout4VR 1.2.72
    // identities verified against the local executable.
    [[nodiscard]] bool installFocusShadowCaptureHooks() noexcept;

    // Called from the exact SDK-verified OMSetRenderTargets boundary. The
    // full-resolution stereo scene depth and 8192x8192x4 shadow-array depth
    // targets used by the exact focus-shadow shader are retained.
    void observeFocusShadowRenderTargets(
        std::uint32_t renderTargetViewCount,
        ID3D11RenderTargetView* const* renderTargets,
        ID3D11DepthStencilView* depthTarget) noexcept;

    // Called by the four owned direct-draw boundaries. It counts draw
    // submissions while a matching shadow-array DSV is current, allowing the
    // consumer capture to distinguish a merely bound resource from one that
    // received direct-draw submissions.
    void observeFocusShadowDepthDraw() noexcept;

    [[nodiscard]] FocusShadowCaptureSnapshot
        focusShadowCaptureSnapshot() noexcept;
}

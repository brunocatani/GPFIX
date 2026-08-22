#include "PCH.h"

#include "fixes/SaoCameraConstants.h"

#include "support/Logger.h"

#include <d3d11.h>

#include <atomic>

namespace gpfix::fixes
{
    namespace
    {
        constexpr UINT kSceneCameraPixelSlot = 12;
        constexpr UINT kSaoSceneCameraComputeSlot = 1;
        constexpr UINT kMinimumSceneCameraRows = 61;

        std::atomic_flag firstResolvedLogged = ATOMIC_FLAG_INIT;
        std::atomic_flag firstUnavailableLogged = ATOMIC_FLAG_INIT;

        [[nodiscard]] bool validSceneCameraBuffer(
            ID3D11Buffer* buffer) noexcept
        {
            if (!buffer) {
                return false;
            }
            D3D11_BUFFER_DESC description{};
            buffer->GetDesc(&description);
            return description.ByteWidth >=
                    kMinimumSceneCameraRows * 16U &&
                (description.BindFlags & D3D11_BIND_CONSTANT_BUFFER) != 0;
        }
    }

    ScopedSaoCameraConstants::ScopedSaoCameraConstants(
        ID3D11DeviceContext* context,
        const bool enabled) noexcept
    {
        if (!enabled || !context) {
            return;
        }

        ID3D11Buffer* sceneCamera{};
        context->PSGetConstantBuffers(
            kSceneCameraPixelSlot,
            1,
            &sceneCamera);
        context->CSGetConstantBuffers(
            kSaoSceneCameraComputeSlot,
            1,
            &original_);
        auto* selected = validSceneCameraBuffer(sceneCamera) ?
            sceneCamera : nullptr;
        context->CSSetConstantBuffers(
            kSaoSceneCameraComputeSlot,
            1,
            &selected);
        if (sceneCamera) {
            sceneCamera->Release();
        }
        context_ = context;
        applied_ = true;

        if (selected) {
            if (!firstResolvedLogged.test_and_set(
                    std::memory_order_relaxed)) {
                logging::info(
                    "World-anchored SAO acquired the current scene-camera constants from PS b12 and bound them transactionally at CS b1.");
            }
        } else if (!firstUnavailableLogged.test_and_set(
                       std::memory_order_relaxed)) {
            logging::warn(
                "World-anchored SAO could not acquire a valid scene-camera buffer; the shader will use its corrected screen-space fallback for this dispatch.");
        }
    }

    ScopedSaoCameraConstants::~ScopedSaoCameraConstants() noexcept
    {
        if (!applied_ || !context_) {
            return;
        }
        context_->CSSetConstantBuffers(
            kSaoSceneCameraComputeSlot,
            1,
            &original_);
        if (original_) {
            original_->Release();
        }
    }
}

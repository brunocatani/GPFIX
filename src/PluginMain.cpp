#include "PCH.h"

#include "fixes/WorldFrustumFix.h"
#include "render/D3D11Probe.h"
#include "runtime/VisualFeatureController.h"
#include "support/Logger.h"

extern "C" __declspec(dllexport) constinit F4SE::PluginVersionData
    F4SEPlugin_Version = []() noexcept {
        F4SE::PluginVersionData version{};
        version.PluginName("GPFIX");
        version.PluginVersion(REL::Version(0, 5, 15));
        version.AuthorName("GPFIX");
        return version;
    }();

namespace
{
    void reportBoundaryFailure(
        const char* boundary,
        const char* detail) noexcept
    {
        char message[1024]{};
        if (detail) {
            std::snprintf(
                message,
                sizeof(message),
                "GPFIX: %s failed: %s\n",
                boundary,
                detail);
        } else {
            std::snprintf(
                message,
                sizeof(message),
                "GPFIX: %s failed with an unknown exception.\n",
                boundary);
        }
        OutputDebugStringA(message);
        gpfix::logging::critical("{}", message);
    }

    void F4SEAPI onF4SEMessage(
        F4SE::MessagingInterface::Message* message) noexcept
    {
        if (!message) {
            return;
        }
        if (message->type == F4SE::MessagingInterface::kGameDataReady) {
            const auto snapshot = gpfix::render::probeSnapshot();
            gpfix::logging::info(
                "GameDataReady probe state: import={}, device={}, methods={}, createCalls={}, shaders={}, dropped={}, saoRawAoAttempts={}, saoRawAoAccepted={}, saoRawAoFallbacks={}, saoBlurAttempts={}, saoBlurAccepted={}, saoBlurFallbacks={}, sslrBlurVsAttempts={}, sslrBlurVsAccepted={}, sslrBlurVsFallbacks={}, sslrPrepassAttempts={}, sslrPrepassAccepted={}, sslrPrepassFallbacks={}, sslrRaytraceAttempts={}, sslrRaytraceAccepted={}, sslrRaytraceFallbacks={}, reflectionCompositeAttempts={}, reflectionCompositeAccepted={}, reflectionCompositeFallbacks={}, waterReflectionAttempts={}, waterReflectionAccepted={}, waterReflectionFallbacks={}.",
                snapshot.importInstalled,
                snapshot.deviceCaptured,
                snapshot.methodHooksInstalled,
                snapshot.deviceCreationCalls,
                snapshot.shaderCount,
                snapshot.droppedShaderCount,
                snapshot.saoRawAoReplacementAttempts,
                snapshot.saoRawAoReplacementAccepted,
                snapshot.saoRawAoStockFallbacks,
                snapshot.saoBlurReplacementAttempts,
                snapshot.saoBlurReplacementAccepted,
                snapshot.saoBlurStockFallbacks,
                snapshot.sslrBlurVertexReplacementAttempts,
                snapshot.sslrBlurVertexReplacementAccepted,
                snapshot.sslrBlurVertexStockFallbacks,
                snapshot.sslrPrepassReplacementAttempts,
                snapshot.sslrPrepassReplacementAccepted,
                snapshot.sslrPrepassStockFallbacks,
                snapshot.sslrRaytraceReplacementAttempts,
                snapshot.sslrRaytraceReplacementAccepted,
                snapshot.sslrRaytraceStockFallbacks,
                snapshot.reflectionCompositeReplacementAttempts,
                snapshot.reflectionCompositeReplacementAccepted,
                snapshot.reflectionCompositeStockFallbacks,
                snapshot.waterReflectionReplacementAttempts,
                snapshot.waterReflectionReplacementAccepted,
                snapshot.waterReflectionStockFallbacks);
            const auto frustum = gpfix::fixes::worldFrustumFixSnapshot();
            gpfix::logging::info(
                "GameDataReady world far-plane state: hook={}, enabled={}, mainCalls={}, extendedCalls={}, rejectedInputs={}.",
                frustum.hookInstalled,
                frustum.enabled,
                frustum.mainCameraCalls,
                frustum.extendedCalls,
                frustum.rejectedInputs);
        }
    }
}

extern "C" __declspec(dllexport) bool F4SEAPI F4SEPlugin_Query(
    const F4SE::QueryInterface* a_f4se,
    F4SE::PluginInfo* a_info) noexcept
{
    try {
        if (!a_f4se || !a_info) {
            return false;
        }
        (void)gpfix::logging::init();
        gpfix::logging::info("=== GPFIX v0.5.25 query ===");

        a_info->infoVersion = F4SE::PluginInfo::kVersion;
        a_info->name = "GPFIX";
        a_info->version = 515;

        if (a_f4se->IsEditor()) {
            gpfix::logging::critical("Editor runtime is unsupported.");
            return false;
        }
        if (!REL::Module::IsVR()) {
            gpfix::logging::critical("Fallout 4 VR runtime is required.");
            return false;
        }

        // F4SEVR 0.6.21 reports its flat-compatible loader domain here.
        // Fallout4VR.exe's executable/layout version is checked separately.
        const auto requiredRuntime = F4SE::RUNTIME_1_10_138;
        if (a_f4se->RuntimeVersion() < requiredRuntime) {
            gpfix::logging::critical(
                "Unsupported F4SE compatibility runtime {} (need >= {}).",
                a_f4se->RuntimeVersion().string(),
                requiredRuntime.string());
            return false;
        }
        const auto executableVersion = REL::Module::get().version();
        if (executableVersion != F4SE::RUNTIME_VR_1_2_72) {
            gpfix::logging::critical(
                "Only Fallout4VR.exe 1.2.72.0 is supported; executable={}, F4SE compatibility runtime={}.",
                executableVersion.string(),
                a_f4se->RuntimeVersion().string());
            return false;
        }
        gpfix::logging::info(
            "Runtime gate passed: Fallout4VR.exe {}, F4SE compatibility runtime {}.",
            executableVersion.string(),
            a_f4se->RuntimeVersion().string());
        return true;
    } catch (const std::exception& error) {
        reportBoundaryFailure("F4SEPlugin_Query", error.what());
        return false;
    } catch (...) {
        reportBoundaryFailure("F4SEPlugin_Query", nullptr);
        return false;
    }
}
extern "C" __declspec(dllexport) bool F4SEAPI F4SEPlugin_Load(
    const F4SE::LoadInterface* a_f4se) noexcept
{
    try {
        if (!a_f4se) {
            return false;
        }
        F4SE::Init(a_f4se, false);
        if (!gpfix::runtime::startVisualFeatureController()) {
            gpfix::logging::critical(
                "Visual feature ownership contract failed; refusing to load rather than writing unverified Fallout4VR state.");
            return false;
        }
        if (!gpfix::render::installEarlyD3D11Probe()) {
            gpfix::logging::critical(
                "Independent D3D11 ownership gate failed; GPFIX remains loaded and rendering stays untouched.");
        }
        if (!gpfix::render::startProbeReporter()) {
            gpfix::logging::warn(
                "Out-of-band reporter could not start; the render boundary remains active.");
        }
        const auto* messaging = F4SE::GetMessagingInterface();
        if (!messaging || !messaging->RegisterListener(onF4SEMessage)) {
            gpfix::logging::critical("F4SE messaging registration failed.");
            return false;
        }
        gpfix::logging::info(
            "GPFIX load complete; visual feature gates and the guarded main-world far-plane experiment are GPFIX-owned with live A/B control, exact stock SAO, real SSLR, exact reflection-composite patching, and bounded focus/directional-shadow identity capture active.");
        return true;
    } catch (const std::exception& error) {
        reportBoundaryFailure("F4SEPlugin_Load", error.what());
        return false;
    } catch (...) {
        reportBoundaryFailure("F4SEPlugin_Load", nullptr);
        return false;
    }
}

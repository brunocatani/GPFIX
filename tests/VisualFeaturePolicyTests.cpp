#include "config/VisualFeaturePolicy.h"

#include <array>
#include <cstddef>
#include <cstdlib>
#include <string>
#include <string_view>

namespace
{
    void require(const bool condition)
    {
        if (!condition) {
            std::abort();
        }
    }

    void testDefaultsMatchProductionPolicy()
    {
        const auto parsed = gpfix::config::parseVisualFeaturePolicy("");
        require(parsed.policy.has_value());
        require(parsed.policy->precipitationOcclusion);
        require(parsed.policy->imageSpaceModifiers);
        require(parsed.policy->sao);
        require(parsed.policy->screenSpaceReflections);
        require(parsed.policy->screenSpaceSubsurfaceScattering);
        require(parsed.policy->lensFlare);
        require(!parsed.policy->focusShadows);
        require(parsed.policy->sunbeams);
        require(parsed.policy->saoMode ==
            gpfix::config::SaoMode::corrected);
        require(parsed.policy->extendedWorldFarPlane);
        require(parsed.policy->sslrFullFix);
        require(parsed.policy->sslrWorldRadiance);
        require(parsed.policy->cubemapStereoFix);
        require(parsed.policy->rawReflectionWorld);
        require(!parsed.policy->rawCubemapWorld);
        require(parsed.policy->focusShadowResourceFix);
        require(parsed.policy->waterReflectionStereoFix);
        require(!parsed.policy->waterReflectionRayDiagnostic);
        require(!parsed.policy->scopedDirectionalAccumulation);
        require(!parsed.policy->sharedCascadeReplay);
    }

    void testTemplateRoundTrips()
    {
        const auto parsed = gpfix::config::parseVisualFeaturePolicy(
            gpfix::config::visualFeaturePolicyTemplate());
        require(parsed.policy.has_value());
        require(parsed.policy->sao);
        require(!parsed.policy->focusShadows);
        require(parsed.policy->sunbeams);
        require(parsed.policy->saoMode ==
            gpfix::config::SaoMode::corrected);
        require(parsed.policy->extendedWorldFarPlane);
        require(parsed.policy->sslrFullFix);
        require(parsed.policy->sslrWorldRadiance);
        require(parsed.policy->cubemapStereoFix);
        require(parsed.policy->rawReflectionWorld);
        require(!parsed.policy->rawCubemapWorld);
        require(parsed.policy->focusShadowResourceFix);
        require(parsed.policy->waterReflectionStereoFix);
        require(!parsed.policy->waterReflectionRayDiagnostic);
        require(!parsed.policy->scopedDirectionalAccumulation);
        require(!parsed.policy->sharedCascadeReplay);
    }

    void testManagedValuesAreCaseInsensitiveAndLiveSwitchable()
    {
        constexpr std::string_view source = R"ini(
[vrdisplay]
bPrecipitationOcclusion=off
bAllowImageSpaceModifiers=NO
bVrAllowSAO=false
bVrAllowScreenSpaceReflections=0
bVrAllowScreenSpaceSubsurfaceScattering=on
bLensFlareVr=YES
bVrAllowFocusShadows=true
[DISPLAY]
bUseSunbeams=0
[SAO]
iMode=2
[WorldCamera]
bExtendedFarPlane=off
[SSLR]
bEnableFullFix=off
bEnableWorldRadiance=no
bRawReflectionWorld=no
bRawCubemapWorld=yes
[Cubemaps]
bEnableStereoFix=false
[FocusShadows]
bEnableResourceFix=0
[Water]
bEnableStereoFix=false
bShowRayDirection=true
[ShadowPerformance]
bScopedDirectionalAccumulation=true
bSharedCascadeReplay=true
)ini";
        const auto parsed = gpfix::config::parseVisualFeaturePolicy(source);
        require(parsed.policy.has_value());
        require(!parsed.policy->precipitationOcclusion);
        require(!parsed.policy->imageSpaceModifiers);
        require(!parsed.policy->sao);
        require(!parsed.policy->screenSpaceReflections);
        require(parsed.policy->screenSpaceSubsurfaceScattering);
        require(parsed.policy->lensFlare);
        require(parsed.policy->focusShadows);
        require(!parsed.policy->sunbeams);
        require(parsed.policy->saoMode == gpfix::config::SaoMode::hbao);
        require(!parsed.policy->extendedWorldFarPlane);
        require(!parsed.policy->sslrFullFix);
        require(!parsed.policy->sslrWorldRadiance);
        require(!parsed.policy->cubemapStereoFix);
        require(!parsed.policy->rawReflectionWorld);
        require(parsed.policy->rawCubemapWorld);
        require(!parsed.policy->focusShadowResourceFix);
        require(!parsed.policy->waterReflectionStereoFix);
        require(parsed.policy->waterReflectionRayDiagnostic);
        require(parsed.policy->scopedDirectionalAccumulation);
        require(parsed.policy->sharedCascadeReplay);
    }

    void testInvalidOrAmbiguousSaveIsRejectedTransactionally()
    {
        const auto invalid = gpfix::config::parseVisualFeaturePolicy(
            "[VRDisplay]\nbVrAllowSAO=maybe\n");
        require(!invalid.policy.has_value());
        require(!invalid.diagnostic.empty());

        const auto duplicate = gpfix::config::parseVisualFeaturePolicy(
            "[Display]\nbUseSunbeams=1\nbUseSunbeams=0\n");
        require(!duplicate.policy.has_value());

        const auto unknown = gpfix::config::parseVisualFeaturePolicy(
            "[VRDisplay]\nbVrAllowMysteryEffect=1\n");
        require(!unknown.policy.has_value());

        const auto invalidWorldCamera =
            gpfix::config::parseVisualFeaturePolicy(
                "[WorldCamera]\nbExtendedFarPlane=100000\n");
        require(!invalidWorldCamera.policy.has_value());

        const auto unknownSslr = gpfix::config::parseVisualFeaturePolicy(
            "[SSLR]\nbUnknownReflectionMode=1\n");
        require(!unknownSslr.policy.has_value());

        const auto unknownSao = gpfix::config::parseVisualFeaturePolicy(
            "[SAO]\nbUseHBAO=1\n");
        require(!unknownSao.policy.has_value());

        const auto invalidAoMode = gpfix::config::parseVisualFeaturePolicy(
            "[SAO]\niMode=4\n");
        require(!invalidAoMode.policy.has_value());
        require(!invalidAoMode.diagnostic.empty());

        const auto duplicateAoMode = gpfix::config::parseVisualFeaturePolicy(
            "[SAO]\niMode=2\niMode=3\n");
        require(!duplicateAoMode.policy.has_value());

        const auto unknownCubemap = gpfix::config::parseVisualFeaturePolicy(
            "[Cubemaps]\nbUnknownFix=1\n");
        require(!unknownCubemap.policy.has_value());

        const auto unknownFocus = gpfix::config::parseVisualFeaturePolicy(
            "[FocusShadows]\nbUnknownFix=1\n");
        require(!unknownFocus.policy.has_value());

        const auto ambiguousSslr = gpfix::config::parseVisualFeaturePolicy(
            "[SSLR]\nbRawReflectionWorld=1\nbRawCubemapWorld=1\n");
        require(!ambiguousSslr.policy.has_value());
        require(!ambiguousSslr.diagnostic.empty());

        const auto unknownWater = gpfix::config::parseVisualFeaturePolicy(
            "[Water]\nbReplaceNativeReflection=1\n");
        require(!unknownWater.policy.has_value());

        const auto unknownShadowPerformance =
            gpfix::config::parseVisualFeaturePolicy(
                "[ShadowPerformance]\nbUnknownFix=1\n");
        require(!unknownShadowPerformance.policy.has_value());
    }

    void testAoModesParseIndependently()
    {
        constexpr std::array modes{
            gpfix::config::SaoMode::vanilla,
            gpfix::config::SaoMode::corrected,
            gpfix::config::SaoMode::hbao,
            gpfix::config::SaoMode::gtao,
        };
        for (std::size_t index = 0; index < modes.size(); ++index) {
            const auto source = "[SAO]\niMode=" + std::to_string(index) +
                "\n";
            const auto parsed =
                gpfix::config::parseVisualFeaturePolicy(source);
            require(parsed.policy.has_value());
            require(parsed.policy->saoMode == modes[index]);
        }
    }

    void testUnrelatedSectionsRemainForwardCompatible()
    {
        const auto parsed = gpfix::config::parseVisualFeaturePolicy(
            "[Diagnostics]\nLogLevel=trace\n[VRDisplay]\nbVrAllowSAO=1\n");
        require(parsed.policy.has_value());
        require(parsed.policy->sao);
    }
}

int main()
{
    testDefaultsMatchProductionPolicy();
    testTemplateRoundTrips();
    testManagedValuesAreCaseInsensitiveAndLiveSwitchable();
    testInvalidOrAmbiguousSaveIsRejectedTransactionally();
    testAoModesParseIndependently();
    testUnrelatedSectionsRemainForwardCompatible();
    return 0;
}

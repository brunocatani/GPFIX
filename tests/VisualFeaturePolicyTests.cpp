#include "config/VisualFeaturePolicy.h"

#include <cstdlib>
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
        require(parsed.policy->saoStereoFix);
        require(!parsed.policy->saoHbao);
        require(!parsed.policy->saoGtao);
        require(parsed.policy->extendedWorldFarPlane);
        require(parsed.policy->sslrFullFix);
        require(parsed.policy->sslrWorldRadiance);
        require(parsed.policy->cubemapStereoFix);
        require(parsed.policy->rawReflectionWorld);
        require(!parsed.policy->rawCubemapWorld);
        require(parsed.policy->focusShadowResourceFix);
        require(parsed.policy->waterReflectionStereoFix);
        require(!parsed.policy->waterReflectionRayDiagnostic);
    }

    void testTemplateRoundTrips()
    {
        const auto parsed = gpfix::config::parseVisualFeaturePolicy(
            gpfix::config::visualFeaturePolicyTemplate());
        require(parsed.policy.has_value());
        require(parsed.policy->sao);
        require(!parsed.policy->focusShadows);
        require(parsed.policy->sunbeams);
        require(parsed.policy->saoStereoFix);
        require(!parsed.policy->saoHbao);
        require(!parsed.policy->saoGtao);
        require(parsed.policy->extendedWorldFarPlane);
        require(parsed.policy->sslrFullFix);
        require(parsed.policy->sslrWorldRadiance);
        require(parsed.policy->cubemapStereoFix);
        require(parsed.policy->rawReflectionWorld);
        require(!parsed.policy->rawCubemapWorld);
        require(parsed.policy->focusShadowResourceFix);
        require(parsed.policy->waterReflectionStereoFix);
        require(!parsed.policy->waterReflectionRayDiagnostic);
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
bEnableStereoFix=off
bUseHBAO=on
bUseGTAO=off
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
        require(!parsed.policy->saoStereoFix);
        require(parsed.policy->saoHbao);
        require(!parsed.policy->saoGtao);
        require(!parsed.policy->extendedWorldFarPlane);
        require(!parsed.policy->sslrFullFix);
        require(!parsed.policy->sslrWorldRadiance);
        require(!parsed.policy->cubemapStereoFix);
        require(!parsed.policy->rawReflectionWorld);
        require(parsed.policy->rawCubemapWorld);
        require(!parsed.policy->focusShadowResourceFix);
        require(!parsed.policy->waterReflectionStereoFix);
        require(parsed.policy->waterReflectionRayDiagnostic);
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
            "[SAO]\nbEnableHbao=1\n");
        require(!unknownSao.policy.has_value());

        const auto ambiguousAo = gpfix::config::parseVisualFeaturePolicy(
            "[SAO]\nbUseHBAO=1\nbUseGTAO=1\n");
        require(!ambiguousAo.policy.has_value());
        require(!ambiguousAo.diagnostic.empty());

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
    }

    void testGtaoModeParsesIndependently()
    {
        const auto parsed = gpfix::config::parseVisualFeaturePolicy(
            "[SAO]\nbEnableStereoFix=1\nbUseHBAO=0\nbUseGTAO=1\n");
        require(parsed.policy.has_value());
        require(parsed.policy->saoStereoFix);
        require(!parsed.policy->saoHbao);
        require(parsed.policy->saoGtao);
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
    testGtaoModeParsesIndependently();
    testUnrelatedSectionsRemainForwardCompatible();
    return 0;
}

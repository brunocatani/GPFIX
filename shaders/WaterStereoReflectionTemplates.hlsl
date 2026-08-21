cbuffer CameraParameters : register(b12)
{
    float4 CameraData[61];
};

cbuffer FarWaterParameters : register(b0)
{
    float4 FarWaterData[7];
};

Texture2D<float4> WaterSceneColor : register(t1);
Texture2D<float4> WaterSceneDepth : register(t7);
SamplerState WaterSceneSampler : register(s1);

struct WaterRaytraceInput
{
    float3 waterNormal : TEXCOORD0;
    float3 receiverView : TEXCOORD1;
    float2 packedUv : TEXCOORD2;
    nointerpolation uint eyeIndex : EYEINDEX;
    float3 eyeRelativeReceiver : TEXCOORD4;
};

float4 multiplyRows(uint firstRow, float4 value)
{
    return float4(
        dot(CameraData[firstRow + 0u], value),
        dot(CameraData[firstRow + 1u], value),
        dot(CameraData[firstRow + 2u], value),
        dot(CameraData[firstRow + 3u], value));
}

float3 transformRows(uint firstRow, float3 value)
{
    return float3(
        dot(CameraData[firstRow + 0u].xyz, value),
        dot(CameraData[firstRow + 1u].xyz, value),
        dot(CameraData[firstRow + 2u].xyz, value));
}

float2 eyeLocalUv(float2 packed, bool rightEye)
{
    return float2(
        (packed.x - (rightEye ? 0.5f : 0.0f)) * 2.0f,
        packed.y);
}

float3 incidentViewFromScreen(float2 packed, bool rightEye)
{
    // Direction and receiver are separate contracts. A fixed clip plane
    // supplies only the angular camera ray, so water depth and eye-relative
    // vertex translation cannot rotate the reflection as the HMD moves.
    const float2 local = eyeLocalUv(packed, rightEye);
    const float4 clip = float4(
        local.x * 2.0f - 1.0f,
        (1.0f - local.y) * 2.0f - 1.0f,
        0.5f,
        1.0f);
    const uint eyeOffset = rightEye ? 4u : 0u;
    const float4 homogeneous = multiplyRows(eyeOffset + 32u, clip);
    return normalize(homogeneous.xyz / homogeneous.w);
}

float3 receiverViewFromScreen(
    WaterRaytraceInput input,
    bool rightEye)
{
    // The stock vertex vector points from the surface toward the eye. The
    // inverse-projected fixed-clip ray already points from the eye toward the
    // surface, which is the receiver direction required by the marcher.
    return incidentViewFromScreen(input.packedUv, rightEye) *
        length(input.eyeRelativeReceiver);
}

float3 stableWaterNormalView(
    WaterRaytraceInput input,
    bool rightEye)
{
    const float3 receiver = receiverViewFromScreen(input, rightEye);
    float3 geometricNormal = cross(ddx(receiver), ddy(receiver));
    const float geometricLengthSquared = dot(
        geometricNormal,
        geometricNormal);
    const float3 currentNormal = normalize(transformRows(
        0u,
        input.waterNormal));
    if (!all(isfinite(geometricNormal)) ||
        !isfinite(geometricLengthSquared) ||
        geometricLengthSquared <= 1.0e-8f) {
        return currentNormal;
    }
    geometricNormal *= rsqrt(geometricLengthSquared);
    if (dot(geometricNormal, currentNormal) < 0.0f) {
        geometricNormal = -geometricNormal;
    }

    const float3 worldXView = normalize(transformRows(
        0u,
        float3(1.0f, 0.0f, 0.0f)));
    const float3 worldYView = normalize(transformRows(
        0u,
        float3(0.0f, 1.0f, 0.0f)));
    const float3 tangentReference =
        abs(dot(worldXView, geometricNormal)) < 0.9f ?
            worldXView : worldYView;
    const float3 tangent = normalize(
        tangentReference - geometricNormal *
            dot(tangentReference, geometricNormal));
    float3 bitangent = normalize(cross(geometricNormal, tangent));
    if (dot(bitangent, worldYView) < 0.0f) {
        bitangent = -bitangent;
    }

    // The stock animated normal is expressed around the water plane's world
    // X/Y/up basis. Preserve its ripple components while replacing only the
    // unstable base orientation with the geometric surface basis.
    const float3 detail = normalize(input.waterNormal);
    return normalize(
        tangent * detail.x +
        bitangent * detail.y +
        geometricNormal * detail.z);
}

float3 reflectedWaterView(
    WaterRaytraceInput input,
    bool rightEye)
{
    return normalize(reflect(
        incidentViewFromScreen(input.packedUv, rightEye),
        stableWaterNormalView(input, rightEye)));
}

float2 packEyeUv(float2 local, bool rightEye)
{
    return float2(
        local.x * 0.5f + (rightEye ? 0.5f : 0.0f),
        local.y);
}

bool reconstructScenePosition(
    float2 packed,
    bool rightEye,
    out float3 position)
{
    uint width;
    uint height;
    WaterSceneDepth.GetDimensions(width, height);
    if (width == 0u || height == 0u) {
        position = 0.0f;
        return false;
    }
    const uint2 pixel = min(
        (uint2)(saturate(packed) * float2(width, height)),
        uint2(width - 1u, height - 1u));
    const float rawDepth = WaterSceneDepth.Load(int3(pixel, 0)).x;
    if (!isfinite(rawDepth)) {
        position = 0.0f;
        return false;
    }

    const bool compressedNear = rawDepth <= 0.01f;
    const float adjustedDepth = compressedNear ?
        rawDepth * 100.0f : rawDepth * 1.01f - 0.01f;
    const float2 local = eyeLocalUv(packed, rightEye);
    const float4 clip = float4(
        local.x * 2.0f - 1.0f,
        (1.0f - local.y) * 2.0f - 1.0f,
        adjustedDepth,
        1.0f);
    const uint eyeOffset = rightEye ? 4u : 0u;
    const uint firstRow = eyeOffset + (compressedNear ? 40u : 32u);
    const float4 homogeneous = multiplyRows(firstRow, clip);
    if (!all(isfinite(homogeneous)) || abs(homogeneous.w) <= 1.0e-6f) {
        position = 0.0f;
        return false;
    }
    position = homogeneous.xyz / homogeneous.w;
    return all(isfinite(position));
}

bool projectPosition(
    float3 position,
    bool rightEye,
    out float2 packed)
{
    const uint eyeOffset = rightEye ? 4u : 0u;
    const float4 clip = multiplyRows(
        eyeOffset + 4u,
        float4(position, 1.0f));
    if (!all(isfinite(clip)) || clip.w <= 1.0e-6f) {
        packed = 0.0f;
        return false;
    }
    const float2 local = float2(
        clip.x / clip.w * 0.5f + 0.5f,
        clip.y / clip.w * -0.5f + 0.5f);
    if (!all(isfinite(local)) ||
        any(local <= 0.0f) || any(local >= 1.0f)) {
        packed = 0.0f;
        return false;
    }
    packed = packEyeUv(local, rightEye);
    return rightEye ? packed.x > 0.5f : packed.x < 0.5f;
}

float3 eyeOriginFromMidpoint(bool rightEye)
{
    const float3 midpoint =
        (CameraData[59u].xyz + CameraData[60u].xyz) * 0.5f;
    return CameraData[rightEye ? 60u : 59u].xyz - midpoint;
}

float3 viewToMidpointWorld(float3 position, bool rightEye)
{
    return transformRows(20u, position) +
        eyeOriginFromMidpoint(rightEye);
}

float3 midpointWorldToView(float3 position, bool rightEye)
{
    return transformRows(
        0u,
        position - eyeOriginFromMidpoint(rightEye));
}

bool projectMidpointWorld(
    float3 position,
    bool rightEye,
    out float2 packed)
{
    return projectPosition(
        midpointWorldToView(position, rightEye),
        rightEye,
        packed);
}

bool reconstructSceneMidpointWorld(
    float2 packed,
    bool rightEye,
    out float3 position)
{
    float3 viewPosition;
    if (!reconstructScenePosition(packed, rightEye, viewPosition)) {
        position = 0.0f;
        return false;
    }
    position = viewToMidpointWorld(viewPosition, rightEye);
    return all(isfinite(position));
}

bool sharedDepthGap(
    float3 rayPosition,
    float3 rayDirection,
    out float gap,
    out float3 scenePosition)
{
    float2 leftUv;
    float2 rightUv;
    float3 leftScene;
    float3 rightScene;
    const bool leftValid =
        projectMidpointWorld(rayPosition, false, leftUv) &&
        reconstructSceneMidpointWorld(leftUv, false, leftScene);
    const bool rightValid =
        projectMidpointWorld(rayPosition, true, rightUv) &&
        reconstructSceneMidpointWorld(rightUv, true, rightScene);
    if (!leftValid && !rightValid) {
        gap = -1.0e20f;
        scenePosition = 0.0f;
        return false;
    }

    const float leftGap = leftValid ?
        dot(rayPosition - leftScene, rayDirection) : -1.0e20f;
    const float rightGap = rightValid ?
        dot(rayPosition - rightScene, rayDirection) : -1.0e20f;
    if (rightGap > leftGap) {
        gap = rightGap;
        scenePosition = rightScene;
    } else {
        gap = leftGap;
        scenePosition = leftScene;
    }
    return isfinite(gap) && gap > -1.0e19f;
}

float4 RaytraceWaterReflectionPS(WaterRaytraceInput input) : SV_Target0
{
    const bool rightEye = input.eyeIndex != 0u;
    const float3 receiver = viewToMidpointWorld(
        receiverViewFromScreen(input, rightEye),
        rightEye);
    const float3 reflection = normalize(transformRows(
        20u,
        reflectedWaterView(input, rightEye)));
    if (!all(isfinite(receiver)) || !all(isfinite(reflection))) {
        return 0.0f;
    }

    static const uint maximumSteps = 32u;
    static const uint refinementSteps = 5u;
    static const float minimumTravel = 2.0f;
    static const float maximumTravel = 1000.0f;
    float previousTravel = minimumTravel;
    float previousGap = 0.0f;
    bool previousValid = false;

    [loop]
    for (uint step = 0u; step < maximumSteps; ++step) {
        const float normalizedStep =
            (float)(step + 1u) / (float)maximumSteps;
        const float travel = lerp(
            minimumTravel,
            maximumTravel,
            normalizedStep * normalizedStep);
        const float3 rayPosition = receiver + reflection * travel;
        float3 scenePosition;
        float gap;
        if (!sharedDepthGap(
            rayPosition,
            reflection,
            gap,
            scenePosition)) {
            previousValid = false;
            continue;
        }

        if (previousValid && previousGap < 0.0f && gap >= 0.0f) {
            float lower = previousTravel;
            float upper = travel;
            float3 hitScene = scenePosition;
            [loop]
            for (uint refine = 0u; refine < refinementSteps; ++refine) {
                const float candidateTravel = (lower + upper) * 0.5f;
                const float3 candidateRay =
                    receiver + reflection * candidateTravel;
                float3 candidateScene;
                float candidateGap;
                if (!sharedDepthGap(
                    candidateRay,
                    reflection,
                    candidateGap,
                    candidateScene)) {
                    lower = candidateTravel;
                    continue;
                }
                if (candidateGap >= 0.0f) {
                    upper = candidateTravel;
                    hitScene = candidateScene;
                } else {
                    lower = candidateTravel;
                }
            }

            const float hitTravel = dot(
                hitScene - receiver,
                reflection);
            const float3 closest = receiver +
                reflection * max(hitTravel, 0.0f);
            const float separation = length(hitScene - closest);
            const float thickness =
                1.0f + max(hitTravel, 0.0f) * 0.01f;
            if (hitTravel > minimumTravel && separation <= thickness) {
                float2 hitUv;
                if (!projectMidpointWorld(
                        hitScene,
                        rightEye,
                        hitUv)) {
                    previousTravel = travel;
                    previousGap = gap;
                    previousValid = true;
                    continue;
                }
                const float2 localHit = eyeLocalUv(hitUv, rightEye);
                const float edge = min(
                    min(localHit.x, 1.0f - localHit.x),
                    min(localHit.y, 1.0f - localHit.y));
                const float edgeFade = saturate(edge / 0.05f);
                const float travelFade =
                    1.0f - saturate(upper / maximumTravel);
                uint width;
                uint height;
                WaterSceneDepth.GetDimensions(width, height);
                const float selfFade = saturate(
                    length(
                        (hitUv - input.packedUv) *
                        float2(width, height)) /
                    4.0f);
                const float separationFade =
                    1.0f - saturate(separation / thickness);
                const float confidence =
                    edgeFade * travelFade * selfFade * separationFade;
                const float3 color = WaterSceneColor.SampleLevel(
                    WaterSceneSampler,
                    hitUv,
                    0.0f).rgb;
                return float4(max(color, 0.0f), confidence);
            }
        }

        previousTravel = travel;
        previousGap = gap;
        previousValid = true;
    }
    return 0.0f;
}

struct FarWaterRaytraceInput
{
    float3 waterNormal : TEXCOORD0;
    float2 rasterPosition : TEXCOORD1;
    float3 eyeRelativeReceiver : TEXCOORD2;
    nointerpolation uint eyeIndex : EYEINDEX;
};

float4 RaytraceFarWaterReflectionPS(
    FarWaterRaytraceInput input) : SV_Target0
{
    WaterRaytraceInput rayInput;
    rayInput.waterNormal = input.waterNormal;
    rayInput.receiverView = input.eyeRelativeReceiver;
    rayInput.packedUv = input.rasterPosition * FarWaterData[0].xy;
    rayInput.eyeIndex = input.eyeIndex;
    rayInput.eyeRelativeReceiver = input.eyeRelativeReceiver;
    return RaytraceWaterReflectionPS(rayInput);
}

float4 VisualizeWaterReflectionDirectionPS(
    WaterRaytraceInput input) : SV_Target0
{
    // Keep the diagnostic on the exact production input contract. Invalid
    // receiver, UV, or eye data is magenta so an input-remap failure cannot
    // look like a valid direction.
    if (!all(isfinite(input.receiverView)) ||
        !all(isfinite(input.packedUv)) || input.eyeIndex > 1u) {
        return float4(1.0f, 0.0f, 1.0f, 1.0f);
    }
    const bool rightEye = input.eyeIndex != 0u;
    const float3 reflectedWorld = normalize(transformRows(
        20u,
        reflectedWaterView(input, rightEye)));
    if (!all(isfinite(reflectedWorld))) {
        return float4(1.0f, 0.0f, 1.0f, 1.0f);
    }
    const float3 encodedDirection =
        saturate(reflectedWorld * 0.5f + 0.5f);
    const float minimumChannel = min(
        encodedDirection.x,
        min(encodedDirection.y, encodedDirection.z));
    const float3 chroma = encodedDirection - minimumChannel;
    const float peak = max(chroma.x, max(chroma.y, chroma.z));
    const float3 hue = peak > 1.0e-4f ?
        chroma / peak : float3(1.0f, 0.0f, 1.0f);
    return float4(0.02f + hue * 0.16f, 1.0f);
}

struct WaterDiagnosticPresentInput
{
    float4 diagnostic : TEXCOORD0;
};

float4 PresentWaterDiagnosticPS(
    WaterDiagnosticPresentInput input) : SV_Target0
{
    // This entry point is inserted after the stock water shader has completed
    // Fresnel, refraction, lighting, water color, and fog. Keep a nontrivial
    // temporary so the bytecode body has the same remappable template shape.
    const float scale = 0.75f + 0.25f * input.diagnostic.a;
    return float4(input.diagnostic.rgb * scale, 1.0f);
}

struct WaterBlendInput
{
    float4 nativeReflection : TEXCOORD0;
    float4 correctedReflection : TEXCOORD1;
};

float4 BlendWaterReflectionPS(WaterBlendInput input) : SV_Target0
{
    // Bethesda's t9/t10 samples were generated for the opaque receiver behind
    // the transparent water. They cannot be a stereo-safe fallback. A miss is
    // zero confidence, which leaves the stable base water/environment color
    // already computed by the stock shader; a hit owns RGB and confidence.
    return input.correctedReflection;
}

// FO4VR ImageSpace[116] / BSImagespaceShaderSAORawAOCS replacement.
// The native sample count, radius, temporal accumulation, and output packing
// are preserved. Packed-atlas coordinates are made explicitly eye-local only
// where projection or history-vector units require it.

cbuffer SaoRawAoParameters : register(b0)
{
    float4 ProjectionInfo;
    float4 SsaoInfo;
    float4 ScreenInfo;
    float4 VrScaleInfo;
};

cbuffer SaoSceneCamera : register(b1)
{
    float4 SceneCameraRotation[6];
};

SamplerState DepthSampler : register(s0);
SamplerState AccumAoSampler : register(s2);
SamplerState MotionVectorSampler : register(s3);

Texture2D<float4> CsZBuffer : register(t0);
Texture2D<float4> Normals : register(t1);
Texture2D<float4> AccumAo : register(t2);
Texture2D<float4> MotionVectors : register(t3);
RWTexture2D<float4> Output : register(u0);

bool isRightEye(int pixelX, uint width)
{
    return (width & 1u) == 0u && pixelX >= int(width >> 1u);
}

int clampInternalEyeSampleX(int centerX, int sampleX, uint width)
{
    if ((width & 1u) != 0u) {
        return sampleX;
    }
    const int boundary = int(width >> 1u);
    if (centerX < boundary && sampleX >= boundary) {
        return boundary - 1;
    }
    if (centerX >= boundary && sampleX < boundary) {
        return boundary;
    }
    return sampleX;
}

float projectionPixelX(float pixelX, uint width)
{
    if ((width & 1u) != 0u) {
        return pixelX + 0.5f;
    }
    const int eyeWidth = int(width >> 1u);
    const float eyeLocalX =
        pixelX - (pixelX >= float(eyeWidth) ? float(eyeWidth) : 0.0f);
    return eyeLocalX * 2.0f + 1.0f;
}

float eyeLocalUvX(float packedUvX, bool rightEye)
{
    return packedUvX * 2.0f - (rightEye ? 1.0f : 0.0f);
}

float clampInternalEyeUv(float packedUvX, bool rightEye, float border)
{
    return rightEye ?
        max(packedUvX, 0.5f + border) :
        min(packedUvX, 0.5f - border);
}

float2 viewRayForPixel(float2 pixel, uint width)
{
    const float2 projectionPixel = float2(
        projectionPixelX(pixel.x, width),
        pixel.y + 0.5f);
    return projectionPixel * ProjectionInfo.xy + ProjectionInfo.zw;
}

float3 transformCameraRows(uint firstRow, float3 value)
{
    return float3(
        dot(SceneCameraRotation[firstRow + 0u].xyz, value),
        dot(SceneCameraRotation[firstRow + 1u].xyz, value),
        dot(SceneCameraRotation[firstRow + 2u].xyz, value));
}

bool projectViewSampleToAoPixel(
    float3 viewPosition,
    bool rightEye,
    uint width,
    uint height,
    out float2 samplePixel)
{
    samplePixel = 0.0f;
    if (!all(isfinite(viewPosition)) || viewPosition.z <= 1.0e-5f ||
        any(abs(ProjectionInfo.xy) <= 1.0e-8f)) {
        return false;
    }
    const float2 projectionPixel =
        (viewPosition.xy / viewPosition.z - ProjectionInfo.zw) /
        ProjectionInfo.xy;
    if (!all(isfinite(projectionPixel))) {
        return false;
    }

    if ((width & 1u) == 0u) {
        const float eyeWidth = float(width >> 1u);
        samplePixel.x = (projectionPixel.x - 1.0f) * 0.5f +
            (rightEye ? eyeWidth : 0.0f);
        const float eyeMinimum = rightEye ? eyeWidth : 0.0f;
        const float eyeMaximum = eyeMinimum + eyeWidth;
        if (samplePixel.x < eyeMinimum || samplePixel.x >= eyeMaximum) {
            return false;
        }
    } else {
        samplePixel.x = projectionPixel.x - 0.5f;
        if (samplePixel.x < 0.0f || samplePixel.x >= float(width)) {
            return false;
        }
    }
    samplePixel.y = projectionPixel.y - 0.5f;
    return samplePixel.y >= 0.0f && samplePixel.y < float(height);
}

[numthreads(16, 16, 1)]
void main(uint3 dispatchThreadId : SV_DispatchThreadID)
{
    const int2 pixel = int2(dispatchThreadId.xy);
    const uint width = uint(ScreenInfo.x);
    const uint height = uint(ScreenInfo.y);
    const bool rightEye = isRightEye(pixel.x, width);
    const float2 rawUv = (float2(pixel) + 0.5f) * ScreenInfo.zw;
    const float2 atlasUv = rawUv * VrScaleInfo.xy;

    const float centerDepth = CsZBuffer.SampleLevel(
        DepthSampler,
        atlasUv,
        0.0f).x;
    const float2 centerRay = viewRayForPixel(float2(pixel), width);
    const float3 centerPosition = float3(
        centerRay * centerDepth,
        centerDepth);

    const float encodedDepth = saturate(centerDepth * 0.000143f);
    const float scaledDepth = encodedDepth * 256.0f;
    const float depthFloor = floor(scaledDepth);
    const float2 packedDepth = float2(
        depthFloor * (1.0f / 256.0f),
        scaledDepth - depthFloor);

    uint randomSeed = dispatchThreadId.x * 3u;
    randomSeed ^= dispatchThreadId.y * (dispatchThreadId.x + 1u);
    randomSeed *= 10u;
    const float rotationSeed = float(randomSeed) +
        (encodedDepth <= 0.5f ? SsaoInfo.x : 0.0f);

    float2 encodedNormal = Normals.Load(
        int3(int2(dispatchThreadId.xy) * 2, 0)).xy;
    encodedNormal = encodedNormal * 4.0f - 2.0f;
    const float encodedNormalLength = dot(encodedNormal, encodedNormal);
    const float normalScale = sqrt(
        1.0f - encodedNormalLength * 0.25f);
    const float3 normal = float3(
        -encodedNormal.x * normalScale,
        encodedNormal.y * normalScale,
        -(1.0f - encodedNormalLength * 0.5f));

    const float3 worldNormalUnnormalized = transformCameraRows(3u, normal);
    const float worldNormalLengthSquared = dot(
        worldNormalUnnormalized,
        worldNormalUnnormalized);
    const float3 worldXAxisRoundTrip = transformCameraRows(
        3u,
        transformCameraRows(0u, float3(1.0f, 0.0f, 0.0f)));
    const float3 cameraRoundTripError =
        worldXAxisRoundTrip - float3(1.0f, 0.0f, 0.0f);
    const bool worldCameraReady =
        all(isfinite(worldNormalUnnormalized)) &&
        all(isfinite(worldXAxisRoundTrip)) &&
        worldNormalLengthSquared > 0.25f &&
        worldNormalLengthSquared < 4.0f &&
        dot(cameraRoundTripError, cameraRoundTripError) < 1.0e-3f;
    const float3 worldNormal = worldCameraReady ?
        worldNormalUnnormalized * rsqrt(worldNormalLengthSquared) :
        float3(0.0f, 0.0f, 1.0f);
    const float3 worldReference = abs(worldNormal.z) < 0.95f ?
        float3(0.0f, 0.0f, 1.0f) :
        float3(1.0f, 0.0f, 0.0f);
    const float3 worldTangent = normalize(cross(
        worldReference,
        worldNormal));
    const float3 worldBitangent = normalize(cross(
        worldNormal,
        worldTangent));

    const float radius = SsaoInfo.y;
    const float radiusPixels = radius * 100.0f / centerDepth;
    const float2 eyeLocalUv = float2(
        eyeLocalUvX(atlasUv.x, rightEye),
        atlasUv.y);
    const float2 screenPosition = eyeLocalUv * 2.0f - 1.0f;
    const float depthBias = max(encodedDepth - 0.3f, 0.0f) * 10.0f +
        SsaoInfo.z;
    const float sampleBias =
        dot(abs(screenPosition), abs(screenPosition)) * 5.0f + depthBias;
    const float radiusSquared = radius * radius;

    float occlusion = 0.0f;
    [loop]
    for (int sampleIndex = 0; sampleIndex < 5; ++sampleIndex) {
        const float sampleOrdinal = float(sampleIndex) + 0.5f;
        const float sampleDistance = radiusPixels * sampleOrdinal * 0.2f;
        // The native frame seed is valid for a screen-space dither, but it
        // rotates a world-space footprint between two visible positions.
        // The golden-angle sequence already distributes all five probes.
        const float angle = sampleOrdinal * 2.512f +
            (worldCameraReady ? 0.0f : rotationSeed);
        float angleSin;
        float angleCos;
        sincos(angle, angleSin, angleCos);
        float2 samplePixel;
        float sampleDistancePixels;
        if (worldCameraReady) {
            const float worldDistance =
                radius * sampleOrdinal * 0.2f;
            const float3 worldOffset = worldDistance *
                (worldTangent * angleCos + worldBitangent * angleSin);
            const float3 sampleTarget = centerPosition +
                transformCameraRows(0u, worldOffset);
            if (!projectViewSampleToAoPixel(
                    sampleTarget,
                    rightEye,
                    width,
                    height,
                    samplePixel)) {
                continue;
            }
            sampleDistancePixels = length(samplePixel - float2(pixel));
        } else {
            const float2 sampleOffset = sampleDistance * float2(
                angleCos,
                angleSin);
            int2 fallbackPixel = pixel + int2(sampleOffset);
            fallbackPixel.x = clampInternalEyeSampleX(
                pixel.x,
                fallbackPixel.x,
                width);
            samplePixel = float2(fallbackPixel);
            sampleDistancePixels = sampleDistance;
        }

        const int mipLevel = clamp(
            int(floor(log2(max(sampleDistancePixels, 1.0f)))) - 3,
            0,
            4);
        const float2 sampleUv =
            (float2(samplePixel) + 0.5f) * ScreenInfo.zw * VrScaleInfo.xy;
        const float sampleDepth = CsZBuffer.SampleLevel(
            DepthSampler,
            sampleUv,
            float(mipLevel)).x;
        const float2 sampleRay = viewRayForPixel(samplePixel, width);
        const float3 samplePosition = float3(
            sampleRay * sampleDepth,
            sampleDepth);
        const float3 delta = samplePosition - centerPosition;
        const float distanceSquared = dot(delta, delta);
        const float normalDistance = dot(delta, normal);
        const float radiusWeight = max(
            radiusSquared - distanceSquared,
            0.0f);
        const float radiusWeightCubed =
            radiusWeight * radiusWeight * radiusWeight;
        const float angleWeight = max(
            (normalDistance - sampleBias) / (distanceSquared + 0.01f),
            0.0f);
        occlusion += radiusWeightCubed * angleWeight;
    }

    const float radiusToSixth =
        radiusSquared * radiusSquared * radiusSquared;
    const float rawAo = max(
        1.0f - (occlusion / radiusToSixth) * SsaoInfo.w,
        0.0f);

    const float2 motion = MotionVectors.SampleLevel(
        MotionVectorSampler,
        atlasUv,
        0.0f).xy;
    const float motionLengthSquared = dot(motion, motion);
    const float2 motionDirection = motion * rsqrt(motionLengthSquared);
    float2 motionProbeUv = atlasUv +
        float2(motionDirection.x * 0.5f, motionDirection.y) * 0.055f;
    motionProbeUv.x = clampInternalEyeUv(
        motionProbeUv.x,
        rightEye,
        ScreenInfo.z * 0.25f);
    const float2 adjacentMotion = MotionVectors.SampleLevel(
        MotionVectorSampler,
        motionProbeUv,
        0.0f).xy;

    const float2 packedMotion = float2(motion.x * 0.5f, motion.y);
    float2 historyUv = (rawUv * VrScaleInfo.xy + packedMotion) *
        VrScaleInfo.zw;
    historyUv.x = clampInternalEyeUv(
        historyUv.x,
        rightEye,
        ScreenInfo.z * 0.5f);
    const float4 history = AccumAo.SampleLevel(
        AccumAoSampler,
        historyUv,
        0.0f);
    const float historyDepth = dot(
        history.yz,
        float2(0.996109f, 0.003891f));
    const float depthAgreement = max(
        1.0f - abs(history.w - historyDepth) * 200.0f,
        0.0f);
    const float motionAgreement = max(
        1.0f - length(motion - adjacentMotion) * 200.0f,
        0.2f);
    const float historyWeight =
        depthAgreement * motionAgreement * 0.99f;
    const float accumulatedAo = lerp(rawAo, history.x, historyWeight);
    const bool rejectDarkHistory = rawAo >= 0.95f && history.x < 0.7f;

    Output[dispatchThreadId.xy] = float4(
        rejectDarkHistory ? rawAo : accumulatedAo,
        packedDepth,
        1.0f);
}

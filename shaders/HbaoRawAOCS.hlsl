// Stereo-safe horizon-based ambient occlusion for the exact FO4VR
// ImageSpace[116] raw-AO contract. Unlike Bethesda SAO, this estimator keeps
// one maximum horizon per azimuth and integrates the projected angular
// occlusion. The native temporal accumulation, packed depth, blur, and final
// composition contracts are preserved.

cbuffer SaoRawAoParameters : register(b0)
{
    float4 ProjectionInfo;
    float4 SsaoInfo;
    float4 ScreenInfo;
    float4 VrScaleInfo;
};

SamplerState DepthSampler : register(s0);
SamplerState AccumAoSampler : register(s2);
SamplerState MotionVectorSampler : register(s3);

Texture2D<float4> CsZBuffer : register(t0);
Texture2D<float4> Normals : register(t1);
Texture2D<float4> AccumAo : register(t2);
Texture2D<float4> MotionVectors : register(t3);
RWTexture2D<float4> Output : register(u0);

static const int DirectionCount = 8;
static const int StepCount = 4;
static const float Pi = 3.14159265358979323846f;
// Bethesda's SAO intensity multiplies a much smaller sixth-power weighted
// contribution. Map it into the normalized horizon-integral domain without
// changing the user's native AO intensity control.
static const float HbaoIntensityScale = 0.25f;

bool isRightEye(int pixelX, uint width)
{
    return (width & 1u) == 0u && pixelX >= int(width >> 1u);
}

int clampInternalEyeSampleX(int centerX, int sampleX, uint width)
{
    if ((width & 1u) != 0u) {
        return clamp(sampleX, 0, int(width) - 1);
    }
    const int boundary = int(width >> 1u);
    if (centerX < boundary) {
        return clamp(sampleX, 0, boundary - 1);
    }
    return clamp(sampleX, boundary, int(width) - 1);
}

float projectionPixelX(int pixelX, uint width)
{
    if ((width & 1u) != 0u) {
        return float(pixelX) + 0.5f;
    }
    const int eyeWidth = int(width >> 1u);
    const int eyeLocalX = pixelX - (pixelX >= eyeWidth ? eyeWidth : 0);
    return float(eyeLocalX * 2 + 1);
}

float clampInternalEyeUv(float packedUvX, bool rightEye, float border)
{
    return rightEye ?
        max(packedUvX, 0.5f + border) :
        min(packedUvX, 0.5f - border);
}

float2 viewRayForPixel(int2 pixel, uint width)
{
    const float2 projectionPixel = float2(
        projectionPixelX(pixel.x, width),
        float(pixel.y) + 0.5f);
    return projectionPixel * ProjectionInfo.xy + ProjectionInfo.zw;
}

float3 reconstructViewPosition(int2 pixel, uint width, float depth)
{
    return float3(viewRayForPixel(pixel, width) * depth, depth);
}

float3 decodeViewNormal(uint2 pixel)
{
    float2 encodedNormal = Normals.Load(int3(int2(pixel) * 2, 0)).xy;
    encodedNormal = encodedNormal * 4.0f - 2.0f;
    const float encodedNormalLength = dot(encodedNormal, encodedNormal);
    const float normalScale = sqrt(saturate(
        1.0f - encodedNormalLength * 0.25f));
    return normalize(float3(
        -encodedNormal.x * normalScale,
        encodedNormal.y * normalScale,
        -(1.0f - encodedNormalLength * 0.5f)));
}

float integrateDirectionHorizon(
    int2 centerPixel,
    uint width,
    uint height,
    float3 centerPosition,
    float3 normal,
    float radius,
    float radiusPixels,
    float horizonBias,
    float directionAngle)
{
    float angleSin;
    float angleCos;
    sincos(directionAngle, angleSin, angleCos);
    const float2 direction = float2(angleCos, angleSin);
    const float radiusSquared = radius * radius;
    float maximumHorizonSin = horizonBias;

    [unroll]
    for (int stepIndex = 0; stepIndex < StepCount; ++stepIndex) {
        const float stepFraction =
            (float(stepIndex) + 1.0f) / float(StepCount);
        const float sampleDistancePixels = radiusPixels * stepFraction;
        const int2 integerOffset = int2(round(
            direction * sampleDistancePixels));
        int2 samplePixel = centerPixel + integerOffset;
        samplePixel.x = clampInternalEyeSampleX(
            centerPixel.x,
            samplePixel.x,
            width);
        samplePixel.y = clamp(samplePixel.y, 0, int(height) - 1);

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
        const float3 samplePosition = reconstructViewPosition(
            samplePixel,
            width,
            sampleDepth);
        const float3 delta = samplePosition - centerPosition;
        const float distanceSquared = dot(delta, delta);
        if (sampleDepth > 0.0f && distanceSquared > 1.0e-4f &&
            distanceSquared < radiusSquared) {
            const float inverseDistance = rsqrt(distanceSquared);
            const float sampleHorizonSin = dot(
                delta * inverseDistance,
                normal);
            const float distanceAttenuation = saturate(
                1.0f - distanceSquared / radiusSquared);
            const float attenuatedHorizonSin = lerp(
                horizonBias,
                sampleHorizonSin,
                distanceAttenuation);
            maximumHorizonSin = max(
                maximumHorizonSin,
                attenuatedHorizonSin);
        }
    }

    const float tangentAngle = asin(saturate(horizonBias));
    const float horizonAngle = asin(saturate(maximumHorizonSin));
    return max(
        sin(horizonAngle) - sin(tangentAngle),
        0.0f);
}

[numthreads(16, 16, 1)]
void main(uint3 dispatchThreadId : SV_DispatchThreadID)
{
    const int2 pixel = int2(dispatchThreadId.xy);
    const uint width = uint(ScreenInfo.x);
    const uint height = uint(ScreenInfo.y);
    if (dispatchThreadId.x >= width || dispatchThreadId.y >= height) {
        return;
    }

    const bool rightEye = isRightEye(pixel.x, width);
    const float2 rawUv = (float2(pixel) + 0.5f) * ScreenInfo.zw;
    const float2 atlasUv = rawUv * VrScaleInfo.xy;
    const float centerDepth = CsZBuffer.SampleLevel(
        DepthSampler,
        atlasUv,
        0.0f).x;
    const float3 centerPosition = reconstructViewPosition(
        pixel,
        width,
        centerDepth);

    const float encodedDepth = saturate(centerDepth * 0.000143f);
    const float scaledDepth = encodedDepth * 256.0f;
    const float depthFloor = floor(scaledDepth);
    const float2 packedDepth = float2(
        depthFloor * (1.0f / 256.0f),
        scaledDepth - depthFloor);

    const float3 normal = decodeViewNormal(dispatchThreadId.xy);
    const float radius = max(SsaoInfo.y, 1.0e-3f);
    const float radiusPixels =
        radius * 100.0f / max(centerDepth, 1.0e-3f);
    const float depthBias = max(encodedDepth - 0.3f, 0.0f) * 10.0f +
        SsaoInfo.z;
    const float horizonBias = saturate(depthBias / radius);

    float projectedOcclusion = 0.0f;
    [unroll]
    for (int directionIndex = 0;
         directionIndex < DirectionCount;
         ++directionIndex) {
        const float directionAngle =
            (float(directionIndex) + 0.5f) *
            (2.0f * Pi / float(DirectionCount));
        projectedOcclusion += integrateDirectionHorizon(
            pixel,
            width,
            height,
            centerPosition,
            normal,
            radius,
            radiusPixels,
            horizonBias,
            directionAngle);
    }
    projectedOcclusion /= float(DirectionCount);
    const float rawAo = saturate(
        1.0f - projectedOcclusion * SsaoInfo.w * HbaoIntensityScale);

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

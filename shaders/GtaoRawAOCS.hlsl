// AO-only stereo GTAO for the exact FO4VR ImageSpace[116] raw-AO contract.
// The visibility-bitmask design is adapted from Intel XeGTAO/GTAO under MIT;
// see licenses/GTAO_THIRD_PARTY_NOTICES.txt. No GI radiance is evaluated.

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

static const uint SliceCount = 3u;
static const uint StepCount = 6u;
static const uint VisibilitySectorCount = 32u;
static const float Pi = 3.14159265358979323846f;
static const float InversePi = 0.31830988618379067154f;
static const float GoldenRatioConjugate = 0.6180339887498948482f;
static const float GtaoThicknessFraction = 0.125f;
static const float GtaoMinimumThicknessFraction = 0.02f;
static const float GtaoPower = 1.0f;
static const float GtaoIntensityScale = 0.25f;
// Screen-space depth becomes unreliable as the receiver normal approaches
// perpendicular to the view. Fade continuously instead of making discrete
// per-sample accept/reject decisions that can diverge between the eyes.
static const float GtaoGrazingFadeStart = 0.10f;
static const float GtaoGrazingFadeEnd = 0.50f;
// Pull only the AO receiver toward the camera to prevent a quantized oblique
// plane from treating its neighboring depth samples as foreground thickness.
// The native packed/history depth remains the unmodified center depth.
static const float GtaoCenterDepthScale = 0.99920f;

bool isRightEye(int pixelX, uint width)
{
    return (width & 1u) == 0u && pixelX >= int(width >> 1u);
}

int eyeLocalPixelX(int pixelX, uint width)
{
    if ((width & 1u) != 0u) {
        return pixelX;
    }
    const int eyeWidth = int(width >> 1u);
    return pixelX - (pixelX >= eyeWidth ? eyeWidth : 0);
}

bool isInsideSourceEye(int centerX, int2 samplePixel, uint2 extent)
{
    if (samplePixel.y < 0 || samplePixel.y >= int(extent.y) ||
        samplePixel.x < 0 || samplePixel.x >= int(extent.x)) {
        return false;
    }
    if ((extent.x & 1u) != 0u) {
        return true;
    }
    const int boundary = int(extent.x >> 1u);
    return (centerX < boundary) == (samplePixel.x < boundary);
}

float projectionPixelX(int pixelX, uint width)
{
    if ((width & 1u) != 0u) {
        return float(pixelX) + 0.5f;
    }
    return float(eyeLocalPixelX(pixelX, width) * 2 + 1);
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

uint hashBits(uint value)
{
    value ^= value >> 16u;
    value *= 0x7FEB352Du;
    value ^= value >> 15u;
    value *= 0x846CA68Bu;
    value ^= value >> 16u;
    return value;
}

float hashUnitFloat(uint value)
{
    return float(hashBits(value) & 0x00FFFFFFu) *
        (1.0f / 16777216.0f);
}

float2 spatiotemporalNoise(int2 pixel, uint width)
{
    const uint localX = uint(max(eyeLocalPixelX(pixel.x, width), 0));
    const uint localY = uint(max(pixel.y, 0));
    const uint spatialSeed =
        localX * 0x9E3779B9u ^ localY * 0x85EBCA6Bu;
    const uint temporalSeed = asuint(SsaoInfo.x);
    return float2(
        hashUnitFloat(spatialSeed ^ temporalSeed),
        hashUnitFloat(spatialSeed ^ temporalSeed ^ 0xC2B2AE35u));
}

// Degree-one Eberly approximation used by the MIT Shader Fast Math library.
// Input is [-1, 1], output is [0, pi], maximum error is approximately 0.009.
float fastAcos(float inputValue)
{
    const float clampedInput = clamp(inputValue, -1.0f, 1.0f);
    const float absoluteInput = abs(clampedInput);
    float result = -0.156583f * absoluteInput + 1.5707963267948966f;
    result *= sqrt(saturate(1.0f - absoluteInput));
    return clampedInput >= 0.0f ? result : Pi - result;
}

uint visibilityIntervalMask(float2 interval)
{
    const float intervalStart = saturate(min(interval.x, interval.y));
    const float intervalEnd = saturate(max(interval.x, interval.y));
    const uint startBit = min(
        uint(round(intervalStart * float(VisibilitySectorCount))),
        VisibilitySectorCount - 1u);
    const uint endBit = min(
        uint(round(intervalEnd * float(VisibilitySectorCount))),
        VisibilitySectorCount);
    if (endBit <= startBit) {
        return 0u;
    }
    const uint bitCount = endBit - startBit;
    const uint lowMask = bitCount >= VisibilitySectorCount ?
        0xFFFFFFFFu : ((1u << bitCount) - 1u);
    return lowMask << startBit;
}

float evaluateGtao(
    int2 pixel,
    uint2 extent,
    float centerDepth,
    float3 centerPosition,
    float3 normal,
    float radius,
    float encodedDepth)
{
    if (centerDepth <= 0.0f) {
        return 1.0f;
    }

    const float3 viewVector = normalize(-centerPosition);
    const float radiusPixels =
        radius * 100.0f / max(centerDepth, 1.0e-3f);
    const float minimumSampleFraction =
        1.3f / max(radiusPixels, 1.0e-3f);
    const float depthBias = max(encodedDepth - 0.3f, 0.0f) * 10.0f +
        SsaoInfo.z;
    const float thickness = max(
        radius * GtaoThicknessFraction - depthBias,
        radius * GtaoMinimumThicknessFraction);
    const float2 noise = spatiotemporalNoise(pixel, extent.x);
    float coveredVisibility = 0.0f;

    [loop]
    for (uint sliceIndex = 0u;
         sliceIndex < SliceCount;
         ++sliceIndex) {
        const float sliceAngle =
            (Pi / float(SliceCount)) *
            (float(sliceIndex) + noise.x);
        float sliceSin;
        float sliceCos;
        sincos(sliceAngle, sliceSin, sliceCos);
        const float3 sliceDirection = float3(sliceCos, sliceSin, 0.0f);
        const float2 screenDirection =
            float2(sliceCos, -sliceSin) * radiusPixels;

        const float3 orthogonalDirection =
            sliceDirection - dot(sliceDirection, viewVector) * viewVector;
        const float orthogonalLengthSquared = dot(
            orthogonalDirection,
            orthogonalDirection);
        if (orthogonalLengthSquared <= 1.0e-6f) {
            continue;
        }
        const float3 sliceAxis = normalize(cross(
            orthogonalDirection,
            viewVector));
        const float3 projectedNormal =
            normal - sliceAxis * dot(normal, sliceAxis);
        const float projectedNormalLengthSquared = dot(
            projectedNormal,
            projectedNormal);
        if (projectedNormalLengthSquared <= 1.0e-6f) {
            continue;
        }
        const float projectedNormalInverseLength = rsqrt(
            projectedNormalLengthSquared);
        const float normalSign =
            dot(orthogonalDirection, projectedNormal) >= 0.0f ? 1.0f : -1.0f;
        const float normalCosine = saturate(
            dot(projectedNormal, viewVector) *
            projectedNormalInverseLength);
        const float projectedNormalAngle =
            normalSign * fastAcos(normalCosine);

        uint visibilityMask = 0u;
        const float stepNoise = frac(
            noise.y + float(sliceIndex) * GoldenRatioConjugate);

        [unroll]
        for (uint sideIndex = 0u; sideIndex < 2u; ++sideIndex) {
            const int sideSign = sideIndex == 0u ? -1 : 1;
            [loop]
            for (uint stepIndex = 0u;
                 stepIndex < StepCount;
                 ++stepIndex) {
                float sampleFraction =
                    (float(stepIndex) + stepNoise) / float(StepCount);
                sampleFraction *= sampleFraction;
                sampleFraction += minimumSampleFraction;
                if (sampleFraction >= 1.0f) {
                    continue;
                }

                const float2 sampleOffset =
                    screenDirection * sampleFraction * float(sideSign);
                const int2 samplePixel = pixel + int2(round(sampleOffset));
                if (!isInsideSourceEye(
                        pixel.x,
                        samplePixel,
                        extent)) {
                    continue;
                }

                const float sampleDistancePixels = length(sampleOffset);
                const int mipLevel = clamp(
                    int(floor(log2(max(sampleDistancePixels, 1.0f)))) - 3,
                    0,
                    4);
                const float2 sampleUv =
                    (float2(samplePixel) + 0.5f) *
                    ScreenInfo.zw * VrScaleInfo.xy;
                const float sampleDepth = CsZBuffer.SampleLevel(
                    DepthSampler,
                    sampleUv,
                    float(mipLevel)).x;
                if (sampleDepth <= 0.0f) {
                    continue;
                }

                const float3 samplePosition = reconstructViewPosition(
                    samplePixel,
                    extent.x,
                    sampleDepth);
                const float3 sampleDelta =
                    samplePosition - centerPosition;
                const float sampleDistanceSquared = dot(
                    sampleDelta,
                    sampleDelta);
                if (sampleDistanceSquared <= 1.0e-4f ||
                    sampleDistanceSquared >= radius * radius) {
                    continue;
                }
                const float3 frontHorizon = normalize(sampleDelta);
                const float3 backHorizon = normalize(
                    sampleDelta - viewVector * thickness);
                const float frontAngle = fastAcos(dot(
                    frontHorizon,
                    viewVector));
                const float backAngle = fastAcos(dot(
                    backHorizon,
                    viewVector));
                float2 angleInterval = sideSign < 0 ?
                    float2(frontAngle, backAngle) :
                    float2(backAngle, frontAngle);
                angleInterval *= -float(sideSign);
                angleInterval = smoothstep(
                    0.0f,
                    1.0f,
                    (angleInterval + projectedNormalAngle) *
                        InversePi + 0.5f);
                visibilityMask |= visibilityIntervalMask(angleInterval);
            }
        }

        coveredVisibility +=
            float(countbits(visibilityMask)) /
            float(VisibilitySectorCount);
    }

    const float averageCoverage = saturate(
        coveredVisibility / float(SliceCount));
    const float shapedOcclusion =
        1.0f - pow(saturate(1.0f - averageCoverage), GtaoPower);
    const float gtaoAccessibility = saturate(
        1.0f - shapedOcclusion * SsaoInfo.w * GtaoIntensityScale);
    const float viewFacing = saturate(dot(normal, viewVector));
    const float grazingReliability = smoothstep(
        GtaoGrazingFadeStart,
        GtaoGrazingFadeEnd,
        viewFacing);
    return lerp(1.0f, gtaoAccessibility, grazingReliability);
}

[numthreads(16, 16, 1)]
void main(uint3 dispatchThreadId : SV_DispatchThreadID)
{
    const int2 pixel = int2(dispatchThreadId.xy);
    const uint2 extent = uint2(ScreenInfo.xy);
    if (dispatchThreadId.x >= extent.x ||
        dispatchThreadId.y >= extent.y) {
        return;
    }

    const bool rightEye = isRightEye(pixel.x, extent.x);
    const float2 rawUv = (float2(pixel) + 0.5f) * ScreenInfo.zw;
    const float2 atlasUv = rawUv * VrScaleInfo.xy;
    const float centerDepth = CsZBuffer.SampleLevel(
        DepthSampler,
        atlasUv,
        0.0f).x;
    const float gtaoCenterDepth = centerDepth * GtaoCenterDepthScale;
    const float3 centerPosition = reconstructViewPosition(
        pixel,
        extent.x,
        gtaoCenterDepth);

    const float encodedDepth = saturate(centerDepth * 0.000143f);
    const float scaledDepth = encodedDepth * 256.0f;
    const float depthFloor = floor(scaledDepth);
    const float2 packedDepth = float2(
        depthFloor * (1.0f / 256.0f),
        scaledDepth - depthFloor);

    const float3 normal = decodeViewNormal(dispatchThreadId.xy);
    const float radius = max(SsaoInfo.y, 1.0e-3f);
    const float rawAo = evaluateGtao(
        pixel,
        extent,
        gtaoCenterDepth,
        centerPosition,
        normal,
        radius,
        encodedDepth);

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

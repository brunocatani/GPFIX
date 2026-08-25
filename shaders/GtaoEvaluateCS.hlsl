// Full-resolution AO-only GTAO. Visibility-bitmask math is adapted from
// Intel XeGTAO/GTAO under MIT. See the staged third-party notice.
#include "GtaoPipelineCommon.hlsli"

SamplerState PointSampler : register(s0);
Texture2D<float> LinearDepth : register(t0);
Texture2D<float2> EncodedNormals : register(t1);
RWTexture2D<float4> RawAo : register(u0);

static const uint SliceCount = 3u;
static const uint StepCount = 6u;
static const float GoldenRatioConjugate = 0.6180339887498948482f;

[numthreads(8, 8, 1)]
void main(uint3 dispatchThreadId : SV_DispatchThreadID)
{
    const uint2 pixel = dispatchThreadId.xy;
    if (pixel.x >= uint(FullExtent.x) || pixel.y >= uint(FullExtent.y)) {
        return;
    }

    const uint eyeIndex = EyeIndexFromPackedX(pixel.x, FullExtent.x);
    const float depth = LinearDepth.Load(int3(pixel, 0));
    const float2 encodedNormal = EncodedNormals.Load(int3(pixel, 0));
    if (depth <= 0.0f || !isfinite(depth)) {
        RawAo[pixel] = float4(1.0f, 0.0f, 0.5f, 0.5f);
        return;
    }

    const float3 centerPosition = FullViewPosition(pixel, depth * 0.99920f);
    const float3 normal = DecodeViewNormal(encodedNormal);
    const float3 viewVector = normalize(-centerPosition);
    const float radius = max(SsaoInfo.y, 1.0e-3f);
    const float radiusPixels = radius * 200.0f / max(depth, 1.0e-3f);
    const float minimumFraction = 1.3f / max(radiusPixels, 1.0f);
    const float thickness = max(radius * 0.08f, 0.25f);
    const uint localX = uint(EyeLocalX(pixel.x, FullExtent.x));
    const uint seed = localX * 0x9E3779B9u ^ pixel.y * 0x85EBCA6Bu ^
        asuint(PipelineInfo.z);
    const float2 noise = float2(HashUnit(seed), HashUnit(seed ^ 0xC2B2AE35u));
    float coveredVisibility = 0.0f;

    [loop]
    for (uint sliceIndex = 0u; sliceIndex < SliceCount; ++sliceIndex) {
        const float angle = Pi / float(SliceCount) *
            (float(sliceIndex) + noise.x);
        float sineValue;
        float cosineValue;
        sincos(angle, sineValue, cosineValue);
        const float3 direction = float3(cosineValue, sineValue, 0.0f);
        const float2 screenDirection =
            float2(cosineValue, -sineValue) * radiusPixels;
        const float3 orthogonal = direction -
            dot(direction, viewVector) * viewVector;
        if (dot(orthogonal, orthogonal) <= 1.0e-6f) {
            continue;
        }
        const float3 axis = normalize(cross(orthogonal, viewVector));
        const float3 projectedNormal = normal - axis * dot(normal, axis);
        const float projectedLengthSquared = dot(projectedNormal, projectedNormal);
        if (projectedLengthSquared <= 1.0e-6f) {
            continue;
        }
        const float normalSign = dot(orthogonal, projectedNormal) >= 0.0f ?
            1.0f : -1.0f;
        const float projectedNormalAngle = normalSign * FastAcos(saturate(
            dot(projectedNormal, viewVector) *
            rsqrt(projectedLengthSquared)));
        uint visibilityMask = 0u;
        const float stepNoise = frac(
            noise.y + float(sliceIndex) * GoldenRatioConjugate);

        [unroll]
        for (uint side = 0u; side < 2u; ++side) {
            const float sideSign = side == 0u ? -1.0f : 1.0f;
            [loop]
            for (uint step = 0u; step < StepCount; ++step) {
                float fraction = (float(step) + stepNoise) /
                    float(StepCount);
                fraction = fraction * fraction + minimumFraction;
                if (fraction >= 1.0f) {
                    continue;
                }
                const float2 sampleOffset =
                    screenDirection * fraction * sideSign;
                const float2 samplePixel = float2(pixel) + sampleOffset;
                if (!InsideEye(samplePixel, FullExtent.xy, eyeIndex)) {
                    continue;
                }
                const float sampleDistance = length(sampleOffset);
                const float mipLevel = clamp(
                    log2(max(sampleDistance, 1.0f)) - 4.0f,
                    0.0f,
                    5.0f);
                const float2 sampleUv =
                    (samplePixel + 0.5f) * FullExtent.zw;
                const float sampleDepth = LinearDepth.SampleLevel(
                    PointSampler, sampleUv, mipLevel);
                if (sampleDepth <= 0.0f || !isfinite(sampleDepth)) {
                    continue;
                }
                const float3 samplePosition = FullViewPosition(
                    samplePixel, sampleDepth);
                const float3 delta = samplePosition - centerPosition;
                const float distanceSquared = dot(delta, delta);
                if (distanceSquared <= 1.0e-4f ||
                    distanceSquared >= radius * radius) {
                    continue;
                }

                const int2 normalPixel = int2(clamp(
                    samplePixel,
                    float2(0.0f, 0.0f),
                    FullExtent.xy - 1.0f));
                const float3 sampleNormal = DecodeViewNormal(
                    EncodedNormals.Load(int3(normalPixel, 0)));
                const float normalAgreement = saturate(dot(normal, sampleNormal));
                const float planeSeparation = abs(dot(delta, normal));
                const float coplanarConfidence = smoothstep(
                    0.96f, 0.995f, normalAgreement);
                const float separatedSurface = smoothstep(
                    thickness * 0.08f,
                    thickness * 0.40f,
                    planeSeparation);
                const float intervalReliability = lerp(
                    1.0f, separatedSurface, coplanarConfidence);

                const float3 frontHorizon = normalize(delta);
                const float3 backHorizon = normalize(
                    delta - viewVector * thickness * intervalReliability);
                const float frontAngle = FastAcos(dot(frontHorizon, viewVector));
                const float backAngle = FastAcos(dot(backHorizon, viewVector));
                float2 interval = sideSign < 0.0f ?
                    float2(frontAngle, backAngle) :
                    float2(backAngle, frontAngle);
                interval *= -sideSign;
                interval = smoothstep(
                    0.0f,
                    1.0f,
                    (interval + projectedNormalAngle) * InversePi + 0.5f);
                visibilityMask |= VisibilityIntervalMask(interval);
            }
        }
        coveredVisibility += float(countbits(visibilityMask)) / 32.0f;
    }

    const float coverage = saturate(coveredVisibility / float(SliceCount));
    const float accessibility = saturate(
        1.0f - coverage * SsaoInfo.w * 0.22f);
    const float3 worldNormal = PipelineInfo.y > 0.5f ?
        ViewNormalToWorld(normal) : normal;
    RawAo[pixel] = float4(
        accessibility,
        depth,
        EncodeOctahedral(worldNormal));
}

#include "GtaoPipelineCommon.hlsli"

Texture2D<float4> FullAo : register(t0);
RWTexture2D<float4> HalfAo : register(u0);

[numthreads(8, 8, 1)]
void main(uint3 dispatchThreadId : SV_DispatchThreadID)
{
    const uint2 pixel = dispatchThreadId.xy;
    if (pixel.x >= uint(HalfExtent.x) || pixel.y >= uint(HalfExtent.y)) return;
    const uint2 basePixel = pixel * 2u;
    float4 samples[4];
    samples[0] = FullAo.Load(int3(basePixel, 0));
    samples[1] = FullAo.Load(int3(basePixel + uint2(1, 0), 0));
    samples[2] = FullAo.Load(int3(basePixel + uint2(0, 1), 0));
    samples[3] = FullAo.Load(int3(basePixel + uint2(1, 1), 0));
    uint referenceIndex = 0u;
    [unroll]
    for (uint index = 1u; index < 4u; ++index) {
        if (samples[index].y > 0.0f &&
            (samples[referenceIndex].y <= 0.0f ||
             samples[index].y < samples[referenceIndex].y)) {
            referenceIndex = index;
        }
    }
    const float4 reference = samples[referenceIndex];
    const float3 referenceNormal = DecodeOctahedral(reference.zw);
    float weightedAo = 0.0f;
    float totalWeight = 0.0f;
    [unroll]
    for (uint sampleIndex = 0u; sampleIndex < 4u; ++sampleIndex) {
        const float depthError = abs(samples[sampleIndex].y - reference.y) /
            max(reference.y, 1.0f);
        const float normalAgreement = saturate(dot(
            referenceNormal, DecodeOctahedral(samples[sampleIndex].zw)));
        const float weight = exp2(-depthError * 128.0f) *
            pow(normalAgreement, 24.0f);
        weightedAo += samples[sampleIndex].x * weight;
        totalWeight += weight;
    }
    HalfAo[pixel] = float4(
        weightedAo / max(totalWeight, 1.0e-5f), reference.yzw);
}

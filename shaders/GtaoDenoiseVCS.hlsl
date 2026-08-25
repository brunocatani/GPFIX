#include "GtaoPipelineCommon.hlsli"

Texture2D<float4> InputAo : register(t0);
RWTexture2D<float4> OutputAo : register(u0);

[numthreads(8, 8, 1)]
void main(uint3 dispatchThreadId : SV_DispatchThreadID)
{
    const uint2 pixel = dispatchThreadId.xy;
    if (pixel.x >= uint(FullExtent.x) || pixel.y >= uint(FullExtent.y)) return;
    const float4 center = InputAo.Load(int3(pixel, 0));
    const uint eyeIndex = EyeIndexFromPackedX(pixel.x, FullExtent.x);
    const float3 centerNormal = DecodeOctahedral(center.zw);
    float weightedAo = 0.0f;
    float totalWeight = 0.0f;
    [unroll]
    for (int offset = -2; offset <= 2; ++offset) {
        const int2 samplePixel = int2(pixel) + int2(0, offset);
        if (!InsideEye(samplePixel, FullExtent.xy, eyeIndex)) continue;
        const float4 sampleValue = InputAo.Load(int3(samplePixel, 0));
        const float depthError = abs(sampleValue.y - center.y) /
            max(center.y, 1.0f);
        const float normalAgreement = saturate(dot(
            centerNormal, DecodeOctahedral(sampleValue.zw)));
        const float spatial = offset == 0 ? 1.0f :
            (abs(offset) == 1 ? 0.60653066f : 0.13533528f);
        const float weight = spatial * exp2(-depthError * 96.0f) *
            pow(normalAgreement, 16.0f);
        weightedAo += sampleValue.x * weight;
        totalWeight += weight;
    }
    OutputAo[pixel] = float4(
        weightedAo / max(totalWeight, 1.0e-5f), center.yzw);
}

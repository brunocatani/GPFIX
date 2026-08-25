#include "GtaoPipelineCommon.hlsli"

Texture2D<float4> SourceAo : register(t0);
RWTexture2D<float4> SynchronizedAo : register(u0);

[numthreads(8, 8, 1)]
void main(uint3 dispatchThreadId : SV_DispatchThreadID)
{
    const uint2 pixel = dispatchThreadId.xy;
    if (pixel.x >= uint(HalfExtent.x) || pixel.y >= uint(HalfExtent.y)) return;
    const float4 center = SourceAo.Load(int3(pixel, 0));
    if (PipelineInfo.y < 0.5f || center.y <= 0.0f) {
        SynchronizedAo[pixel] = center;
        return;
    }
    const uint eyeIndex = EyeIndexFromPackedX(pixel.x, HalfExtent.x);
    const uint otherEye = 1u - eyeIndex;
    const float3 viewPosition = HalfViewPosition(pixel, center.y);
    const float3 absoluteWorld = ViewToAbsoluteWorld(viewPosition, eyeIndex);
    float2 otherUv;
    float predictedDepth;
    if (!ProjectAbsoluteWorld(
            absoluteWorld,
            otherEye,
            false,
            otherUv,
            predictedDepth)) {
        SynchronizedAo[pixel] = center;
        return;
    }
    const int2 otherPixel = int2(clamp(
        floor(otherUv * HalfExtent.xy),
        float2(0.0f, 0.0f),
        HalfExtent.xy - 1.0f));
    const float4 other = SourceAo.Load(int3(otherPixel, 0));
    const float depthError = abs(other.y - predictedDepth) /
        max(predictedDepth, 1.0f);
    const float normalAgreement = dot(
        DecodeOctahedral(center.zw),
        DecodeOctahedral(other.zw));
    if (other.y <= 0.0f || depthError > 0.0125f ||
        normalAgreement < 0.97f) {
        SynchronizedAo[pixel] = center;
        return;
    }
    const float confidence = saturate(1.0f - depthError * 80.0f) *
        smoothstep(0.97f, 0.995f, normalAgreement);
    SynchronizedAo[pixel] = float4(
        lerp(center.x, other.x, confidence * 0.5f),
        center.yzw);
}

#include "GtaoPipelineCommon.hlsli"

Texture2D<float4> SourceAo : register(t0);
RWTexture2D<float4> EngineAo : register(u0);

[numthreads(8, 8, 1)]
void main(uint3 dispatchThreadId : SV_DispatchThreadID)
{
    const uint2 pixel = dispatchThreadId.xy;
    if (pixel.x >= uint(HalfExtent.x) || pixel.y >= uint(HalfExtent.y)) return;
    const float4 source = SourceAo.Load(int3(pixel, 0));
    const float encodedDepth = saturate(source.y * 0.000143f);
    const float scaledDepth = encodedDepth * 256.0f;
    const float depthFloor = floor(scaledDepth);
    EngineAo[pixel] = float4(
        source.x,
        depthFloor / 256.0f,
        scaledDepth - depthFloor,
        1.0f);
}

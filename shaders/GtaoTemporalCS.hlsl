#include "GtaoPipelineCommon.hlsli"

SamplerState PointSampler : register(s0);
Texture2D<float4> CurrentAo : register(t0);
Texture2D<float4> PreviousAo : register(t1);
Texture2D<float2> MotionVectors : register(t2);
RWTexture2D<float4> AccumulatedAo : register(u0);

[numthreads(8, 8, 1)]
void main(uint3 dispatchThreadId : SV_DispatchThreadID)
{
    const uint2 pixel = dispatchThreadId.xy;
    if (pixel.x >= uint(FullExtent.x) || pixel.y >= uint(FullExtent.y)) {
        return;
    }
    const float4 current = CurrentAo.Load(int3(pixel, 0));
    if (current.y <= 0.0f || PipelineInfo.x < 0.5f) {
        AccumulatedAo[pixel] = current;
        return;
    }

    const uint eyeIndex = EyeIndexFromPackedX(pixel.x, FullExtent.x);
    float2 historyUv = 0.0f;
    float predictedDepth = current.y;
    bool validHistoryUv = false;
    if (PipelineInfo.y > 0.5f) {
        const float3 currentView = FullViewPosition(pixel, current.y);
        const float3 world = ViewToAbsoluteWorld(currentView, eyeIndex);
        validHistoryUv = ProjectAbsoluteWorld(
            world,
            eyeIndex,
            true,
            historyUv,
            predictedDepth);
    }
    if (!validHistoryUv) {
        const float2 currentUv = (float2(pixel) + 0.5f) * FullExtent.zw;
        const float2 motion = MotionVectors.SampleLevel(
            PointSampler, currentUv, 0.0f);
        historyUv = currentUv + float2(motion.x * 0.5f, motion.y);
        const float eyeMinimum = eyeIndex == 0u ? 0.0f : 0.5f;
        validHistoryUv = historyUv.x >= eyeMinimum &&
            historyUv.x < eyeMinimum + 0.5f &&
            historyUv.y >= 0.0f && historyUv.y < 1.0f;
    }
    if (!validHistoryUv) {
        AccumulatedAo[pixel] = current;
        return;
    }

    const int2 historyPixel = int2(clamp(
        floor(historyUv * FullExtent.xy),
        float2(0.0f, 0.0f),
        FullExtent.xy - 1.0f));
    const float4 history = PreviousAo.Load(int3(historyPixel, 0));
    const float depthError = abs(history.y - predictedDepth) /
        max(predictedDepth, 1.0f);
    const float normalAgreement = dot(
        DecodeOctahedral(current.zw),
        DecodeOctahedral(history.zw));
    if (history.y <= 0.0f || depthError > 0.02f ||
        normalAgreement < 0.94f) {
        AccumulatedAo[pixel] = current;
        return;
    }

    float minimumAo = 1.0f;
    float maximumAo = 0.0f;
    [unroll]
    for (int y = -1; y <= 1; ++y) {
        [unroll]
        for (int x = -1; x <= 1; ++x) {
            const int2 samplePixel = int2(pixel) + int2(x, y);
            if (!InsideEye(samplePixel, FullExtent.xy, eyeIndex)) {
                continue;
            }
            const float sampleAo = CurrentAo.Load(int3(samplePixel, 0)).x;
            minimumAo = min(minimumAo, sampleAo);
            maximumAo = max(maximumAo, sampleAo);
        }
    }
    const float clampedHistory = clamp(history.x, minimumAo, maximumAo);
    const float confidence = saturate(1.0f - depthError * 50.0f) *
        smoothstep(0.94f, 0.995f, normalAgreement);
    AccumulatedAo[pixel] = float4(
        lerp(current.x, clampedHistory, confidence * 0.90f),
        current.yzw);
}

cbuffer SaoRawAoParameters : register(b0)
{
    float4 ProjectionInfo;
    float4 SsaoInfo;
    float4 ScreenInfo;
    float4 VrScaleInfo;
};

cbuffer GtaoPipelineParameters : register(b1)
{
    float4 FullExtent;
    float4 HalfExtent;
    row_major float4x4 CurrentViewProjection[2];
    row_major float4x4 PreviousViewProjection[2];
    row_major float4x4 InverseView;
    float4 CurrentPositionAdjust[2];
    float4 PreviousPositionAdjust[2];
    float4 PipelineInfo;
};

static const float Pi = 3.14159265358979323846f;
static const float InversePi = 0.31830988618379067154f;

uint EyeIndexFromPackedX(float packedX, float packedWidth)
{
    return packedX >= packedWidth * 0.5f ? 1u : 0u;
}
float EyeLocalX(float packedX, float packedWidth)
{
    const float eyeWidth = packedWidth * 0.5f;
    return packedX - (packedX >= eyeWidth ? eyeWidth : 0.0f);
}

bool InsideEye(float2 packedPixel, float2 extent, uint eyeIndex)
{
    const float eyeWidth = extent.x * 0.5f;
    const float minimumX = eyeIndex == 0u ? 0.0f : eyeWidth;
    return packedPixel.x >= minimumX &&
        packedPixel.x < minimumX + eyeWidth &&
        packedPixel.y >= 0.0f && packedPixel.y < extent.y;
}

float3 DecodeViewNormal(float2 encoded)
{
    encoded = encoded * 4.0f - 2.0f;
    const float encodedLength = dot(encoded, encoded);
    const float scale = sqrt(saturate(1.0f - encodedLength * 0.25f));
    return normalize(float3(
        -encoded.x * scale,
        encoded.y * scale,
        -(1.0f - encodedLength * 0.5f)));
}

float2 EncodeOctahedral(float3 normal)
{
    normal /= abs(normal.x) + abs(normal.y) + abs(normal.z) + 1.0e-6f;
    float2 encoded = normal.xy;
    if (normal.z < 0.0f) {
        encoded = (1.0f - abs(encoded.yx)) *
            float2(encoded.x >= 0.0f ? 1.0f : -1.0f,
                   encoded.y >= 0.0f ? 1.0f : -1.0f);
    }
    return encoded * 0.5f + 0.5f;
}

float3 DecodeOctahedral(float2 encoded)
{
    float2 value = encoded * 2.0f - 1.0f;
    float3 normal = float3(value, 1.0f - abs(value.x) - abs(value.y));
    if (normal.z < 0.0f) {
        normal.xy = (1.0f - abs(normal.yx)) *
            float2(normal.x >= 0.0f ? 1.0f : -1.0f,
                   normal.y >= 0.0f ? 1.0f : -1.0f);
    }
    return normalize(normal);
}

float2 FullProjectionCoordinate(float2 packedPixel)
{
    return float2(
        EyeLocalX(packedPixel.x, FullExtent.x) + 0.5f,
        (packedPixel.y + 0.5f) * 0.5f);
}

float2 HalfProjectionCoordinate(float2 packedPixel)
{
    return float2(
        EyeLocalX(packedPixel.x, HalfExtent.x) * 2.0f + 1.0f,
        packedPixel.y + 0.5f);
}

float3 FullViewPosition(float2 packedPixel, float depth)
{
    const float2 ray = FullProjectionCoordinate(packedPixel) *
        ProjectionInfo.xy + ProjectionInfo.zw;
    return float3(ray * depth, depth);
}

float3 HalfViewPosition(float2 packedPixel, float depth)
{
    const float2 ray = HalfProjectionCoordinate(packedPixel) *
        ProjectionInfo.xy + ProjectionInfo.zw;
    return float3(ray * depth, depth);
}

float3 ViewToAbsoluteWorld(float3 viewPosition, uint eyeIndex)
{
    return mul(InverseView, float4(viewPosition, 1.0f)).xyz +
        CurrentPositionAdjust[eyeIndex].xyz;
}

float3 ViewNormalToWorld(float3 viewNormal)
{
    return normalize(mul((float3x3)InverseView, viewNormal));
}

bool ProjectAbsoluteWorld(
    float3 absoluteWorld,
    uint eyeIndex,
    bool previousFrame,
    out float2 packedUv,
    out float predictedDepth)
{
    const float3 positionAdjust = previousFrame ?
        PreviousPositionAdjust[eyeIndex].xyz :
        CurrentPositionAdjust[eyeIndex].xyz;
    const float4 clip = mul(
        previousFrame ? PreviousViewProjection[eyeIndex] :
            CurrentViewProjection[eyeIndex],
        float4(absoluteWorld - positionAdjust, 1.0f));
    if (!all(isfinite(clip)) || abs(clip.w) <= 1.0e-5f) {
        packedUv = 0.0f;
        predictedDepth = 0.0f;
        return false;
    }
    const float2 eyeUv = float2(
        clip.x / clip.w * 0.5f + 0.5f,
        0.5f - clip.y / clip.w * 0.5f);
    packedUv = float2(
        eyeUv.x * 0.5f + (eyeIndex == 0u ? 0.0f : 0.5f),
        eyeUv.y);
    predictedDepth = abs(clip.w);
    return all(eyeUv >= 0.0f) && all(eyeUv < 1.0f);
}

float FastAcos(float inputValue)
{
    const float value = clamp(inputValue, -1.0f, 1.0f);
    const float absoluteValue = abs(value);
    float result = (-0.156583f * absoluteValue + 1.5707963267948966f) *
        sqrt(saturate(1.0f - absoluteValue));
    return value >= 0.0f ? result : Pi - result;
}

uint VisibilityIntervalMask(float2 interval)
{
    const float first = saturate(min(interval.x, interval.y));
    const float last = saturate(max(interval.x, interval.y));
    const uint startBit = min(uint(round(first * 32.0f)), 31u);
    const uint endBit = min(uint(round(last * 32.0f)), 32u);
    if (endBit <= startBit) {
        return 0u;
    }
    const uint count = endBit - startBit;
    const uint mask = count >= 32u ? 0xFFFFFFFFu :
        ((1u << count) - 1u);
    return mask << startBit;
}

uint HashBits(uint value)
{
    value ^= value >> 16u;
    value *= 0x7FEB352Du;
    value ^= value >> 15u;
    value *= 0x846CA68Bu;
    value ^= value >> 16u;
    return value;
}

float HashUnit(uint value)
{
    return float(HashBits(value) & 0x00FFFFFFu) /
        16777216.0f;
}

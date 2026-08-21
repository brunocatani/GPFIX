// Build receiver-world geometry for the private SSLR screen history. The
// matching color is copied from the exact raytrace render target after its
// draw. Keeping geometry separate permits strict world-position rejection
// during the next frame's reprojection.

Texture2D<float> ReceiverViewDepth : register(t0);
RWTexture2D<float4> OutputReceiverWorld : register(u0);

cbuffer Fo4VrSceneConstants : register(b12)
{
    float4 Scene[61];
};

float4 multiplyRows(uint firstRow, float4 value)
{
    return float4(
        dot(Scene[firstRow + 0u], value),
        dot(Scene[firstRow + 1u], value),
        dot(Scene[firstRow + 2u], value),
        dot(Scene[firstRow + 3u], value));
}

float3 transformRows(uint firstRow, float3 value)
{
    return float3(
        dot(Scene[firstRow + 0u].xyz, value),
        dot(Scene[firstRow + 1u].xyz, value),
        dot(Scene[firstRow + 2u].xyz, value));
}

[numthreads(8, 8, 1)]
void main(uint3 dispatchId : SV_DispatchThreadID)
{
    uint width;
    uint height;
    ReceiverViewDepth.GetDimensions(width, height);
    if (dispatchId.x >= width || dispatchId.y >= height || width < 2u ||
        (width & 1u) != 0u) {
        return;
    }

    const float viewDepth = ReceiverViewDepth.Load(int3(dispatchId.xy, 0));
    if (!isfinite(viewDepth) || viewDepth <= 1.0e-5f) {
        OutputReceiverWorld[dispatchId.xy] = 0.0f;
        return;
    }

    const uint eyeWidth = width / 2u;
    const uint eye = dispatchId.x >= eyeWidth ? 1u : 0u;
    const uint localX = dispatchId.x - eye * eyeWidth;
    const float2 localUv = (float2(localX, dispatchId.y) + 0.5f) /
        float2(eyeWidth, height);
    const float4 clipPosition = float4(
        localUv.x * 2.0f - 1.0f,
        (1.0f - localUv.y) * 2.0f - 1.0f,
        0.5f,
        1.0f);
    const float4 eyeRayH = multiplyRows(32u + eye * 4u, clipPosition);
    if (!all(isfinite(eyeRayH)) || abs(eyeRayH.w) <= 1.0e-6f) {
        OutputReceiverWorld[dispatchId.xy] = 0.0f;
        return;
    }
    const float3 eyeRay = eyeRayH.xyz / eyeRayH.w;
    if (!all(isfinite(eyeRay)) || abs(eyeRay.z) <= 1.0e-6f) {
        OutputReceiverWorld[dispatchId.xy] = 0.0f;
        return;
    }
    const float3 receiverView = eyeRay * (viewDepth / eyeRay.z);
    const float3 receiverWorld =
        Scene[59u + eye].xyz + transformRows(20u, receiverView);
    OutputReceiverWorld[dispatchId.xy] =
        all(isfinite(receiverWorld)) ? float4(receiverWorld, 1.0f) : 0.0f;
}

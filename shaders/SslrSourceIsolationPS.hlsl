// Diagnostic-only SSLR raytrace replacement. A zero alpha result makes the
// existing DFComposite path choose its cubemap fallback without modifying the
// composite shader or any production configuration.

float4 main() : SV_Target0
{
    return 0.0f;
}

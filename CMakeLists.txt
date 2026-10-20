cmake_minimum_required(VERSION 4.2)

set(NAME "GPFIX")
set(VERSION 0.6.0)
set(ROOT_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
set(SOURCE_DIR "${ROOT_DIR}/src")
get_filename_component(WORKSPACE_ROOT "${ROOT_DIR}/../.." ABSOLUTE)

if(PROJECT_SOURCE_DIR STREQUAL PROJECT_BINARY_DIR)
  message(FATAL_ERROR "In-source builds are not allowed")
endif()

if(NOT DEFINED VCPKG_ROOT AND DEFINED ENV{VCPKG_ROOT})
  set(VCPKG_ROOT "$ENV{VCPKG_ROOT}")
endif()
if(DEFINED VCPKG_ROOT)
  set(CMAKE_TOOLCHAIN_FILE
    "${VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake" CACHE STRING "")
  set(VCPKG_TARGET_TRIPLET "x64-windows-static" CACHE STRING "")
  set(CMAKE_MSVC_RUNTIME_LIBRARY
    "MultiThreaded$<$<CONFIG:Debug>:Debug>" CACHE STRING "")
else()
  message(FATAL_ERROR "VCPKG_ROOT is not set")
endif()

if(DEFINED COMMON_LIB_F4VR_PATH AND NOT COMMON_LIB_F4VR_PATH STREQUAL "")
  set(COMMON_LIB_F4VR_PATH_SELECTED
    "${COMMON_LIB_F4VR_PATH}" CACHE PATH "" FORCE)
else()
  set(COMMON_LIB_F4VR_PATH_SELECTED
    "${WORKSPACE_ROOT}/libraries_and_tools/CommonLibF4VR"
    CACHE PATH "" FORCE)
endif()
if(NOT EXISTS
    "${COMMON_LIB_F4VR_PATH_SELECTED}/CommonLibF4/include/REL/Relocation.h")
  message(FATAL_ERROR
    "CommonLibF4VR path not found in '${COMMON_LIB_F4VR_PATH_SELECTED}'")
endif()

project(${NAME} VERSION ${VERSION} LANGUAGES CXX)

set(PLUGIN_SOURCE "${SOURCE_DIR}/PluginMain.cpp")
set(VISUAL_POLICY_HEADER "${SOURCE_DIR}/config/VisualFeaturePolicy.h")
set(VISUAL_POLICY_SOURCE "${SOURCE_DIR}/config/VisualFeaturePolicy.cpp")
set(VISUAL_CONTROLLER_HEADER
  "${SOURCE_DIR}/runtime/VisualFeatureController.h")
set(VISUAL_CONTROLLER_SOURCE
  "${SOURCE_DIR}/runtime/VisualFeatureController.cpp")
set(PROBE_SOURCE "${SOURCE_DIR}/render/D3D11Probe.cpp")
set(CATALOG_SOURCE "${SOURCE_DIR}/diagnostics/ShaderCatalog.cpp")
set(SAO_FIX_SOURCE "${SOURCE_DIR}/fixes/SaoFix.cpp")
set(GTAO_PIPELINE_HEADER "${SOURCE_DIR}/fixes/GtaoPipeline.h")
set(GTAO_PIPELINE_SOURCE "${SOURCE_DIR}/fixes/GtaoPipeline.cpp")
set(SSLR_RAYTRACE_PATCH_SOURCE
  "${SOURCE_DIR}/fixes/SslrRaytracePatch.cpp")
set(SSLR_FIX_HEADER "${SOURCE_DIR}/fixes/SslrFix.h")
set(SSLR_FIX_SOURCE "${SOURCE_DIR}/fixes/SslrFix.cpp")
set(SSLR_WORLD_RADIANCE_HEADER
  "${SOURCE_DIR}/fixes/SslrWorldRadiance.h")
set(SSLR_WORLD_RADIANCE_SOURCE
  "${SOURCE_DIR}/fixes/SslrWorldRadiance.cpp")
set(COMPUTE_STATE_SCOPE_HEADER
  "${SOURCE_DIR}/render/ComputeStateScope.h")
set(COMPUTE_STATE_SCOPE_SOURCE
  "${SOURCE_DIR}/render/ComputeStateScope.cpp")
set(REFLECTION_COMPOSITE_FIX_HEADER
  "${SOURCE_DIR}/fixes/ReflectionCompositeFix.h")
set(REFLECTION_COMPOSITE_FIX_SOURCE
  "${SOURCE_DIR}/fixes/ReflectionCompositeFix.cpp")
set(REFLECTION_COMPOSITE_PATCH_SOURCE
  "${SOURCE_DIR}/fixes/ReflectionCompositePatch.cpp")
set(FOCUS_SHADOW_CAPTURE_HEADER
  "${SOURCE_DIR}/diagnostics/FocusShadowCapture.h")
set(FOCUS_SHADOW_CAPTURE_SOURCE
  "${SOURCE_DIR}/diagnostics/FocusShadowCapture.cpp")
set(SHADOW_PHASE0_PROFILER_HEADER
  "${SOURCE_DIR}/diagnostics/ShadowPhase0Profiler.h")
set(SHADOW_PHASE0_PROFILER_SOURCE
  "${SOURCE_DIR}/diagnostics/ShadowPhase0Profiler.cpp")
set(FOCUS_SHADOW_RESOURCE_FIX_HEADER
  "${SOURCE_DIR}/fixes/FocusShadowResourceFix.h")
set(FOCUS_SHADOW_RESOURCE_FIX_SOURCE
  "${SOURCE_DIR}/fixes/FocusShadowResourceFix.cpp")
set(WORLD_FRUSTUM_FIX_HEADER
  "${SOURCE_DIR}/fixes/WorldFrustumFix.h")
set(WORLD_FRUSTUM_FIX_SOURCE
  "${SOURCE_DIR}/fixes/WorldFrustumFix.cpp")
set(WATER_SHADER_TRANSFORMER_HEADER
  "${SOURCE_DIR}/fixes/WaterShaderTransformer.h")
set(WATER_SHADER_TRANSFORMER_SOURCE
  "${SOURCE_DIR}/fixes/WaterShaderTransformer.cpp")
set(WATER_REFLECTION_FIX_HEADER
  "${SOURCE_DIR}/fixes/WaterReflectionFix.h")
set(WATER_REFLECTION_FIX_SOURCE
  "${SOURCE_DIR}/fixes/WaterReflectionFix.cpp")
set(WATER_REFLECTION_RESOURCES_HEADER
  "${SOURCE_DIR}/fixes/WaterReflectionResources.h")
set(WATER_REFLECTION_RESOURCES_SOURCE
  "${SOURCE_DIR}/fixes/WaterReflectionResources.cpp")
set(SAO_BLUR_SHADER_SOURCE "${ROOT_DIR}/shaders/SaoBlurHCS.hlsl")
set(SAO_RAW_SHADER_SOURCE "${ROOT_DIR}/shaders/SaoRawAOCS.hlsl")
set(HBAO_RAW_SHADER_SOURCE "${ROOT_DIR}/shaders/HbaoRawAOCS.hlsl")
set(GTAO_PIPELINE_COMMON_SOURCE
  "${ROOT_DIR}/shaders/GtaoPipelineCommon.hlsli")
set(GTAO_NOTICE_FILE
  "${ROOT_DIR}/licenses/GTAO_THIRD_PARTY_NOTICES.txt")
set(SSLR_BLUR_SHADER_SOURCE "${ROOT_DIR}/shaders/SslrBlurHVS.hlsl")
set(SSLR_PREPASS_SHADER_SOURCE "${ROOT_DIR}/shaders/SslrPrepassPS.hlsl")
set(SSLR_RAYTRACE_SHADER_SOURCE "${ROOT_DIR}/shaders/SslrRaytracePS.hlsl")
set(SSLR_WORLD_RADIANCE_SHADER_SOURCE
  "${ROOT_DIR}/shaders/SslrWorldRadianceCS.hlsl")
set(WATER_STEREO_REFLECTION_SHADER_SOURCE
  "${ROOT_DIR}/shaders/WaterStereoReflectionTemplates.hlsl")
set(GENERATED_SHADER_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
set(SAO_BLUR_SHADER_BINARY
  "${GENERATED_SHADER_DIR}/gpfix_sao_blur_h_cs.dxbc")
set(SAO_BLUR_SHADER_HEADER
  "${GENERATED_SHADER_DIR}/gpfix_sao_blur_h_cs.h")
set(SAO_RAW_SHADER_BINARY
  "${GENERATED_SHADER_DIR}/gpfix_sao_raw_ao_cs.dxbc")
set(SAO_RAW_SHADER_HEADER
  "${GENERATED_SHADER_DIR}/gpfix_sao_raw_ao_cs.h")
set(HBAO_RAW_SHADER_BINARY
  "${GENERATED_SHADER_DIR}/gpfix_hbao_raw_ao_cs.dxbc")
set(HBAO_RAW_SHADER_HEADER
  "${GENERATED_SHADER_DIR}/gpfix_hbao_raw_ao_cs.h")
set(SSLR_BLUR_SHADER_BINARY
  "${GENERATED_SHADER_DIR}/gpfix_sslr_blur_h_vs.dxbc")
set(SSLR_BLUR_SHADER_HEADER
  "${GENERATED_SHADER_DIR}/gpfix_sslr_blur_h_vs.h")
set(SSLR_PREPASS_SHADER_BINARY
  "${GENERATED_SHADER_DIR}/gpfix_sslr_prepass_ps.dxbc")
set(SSLR_PREPASS_SHADER_HEADER
  "${GENERATED_SHADER_DIR}/gpfix_sslr_prepass_ps.h")
set(SSLR_RAYTRACE_SHADER_BINARY
  "${GENERATED_SHADER_DIR}/gpfix_sslr_raytrace_ps.dxbc")
set(SSLR_RAYTRACE_SHADER_HEADER
  "${GENERATED_SHADER_DIR}/gpfix_sslr_raytrace_ps.h")
set(SSLR_WORLD_RADIANCE_SHADER_BINARY
  "${GENERATED_SHADER_DIR}/gpfix_sslr_world_radiance_cs.dxbc")
set(SSLR_WORLD_RADIANCE_SHADER_HEADER
  "${GENERATED_SHADER_DIR}/gpfix_sslr_world_radiance_cs.h")
set(WATER_STEREO_REFLECTION_SAMPLE_BINARY
  "${GENERATED_SHADER_DIR}/gpfix_water_reflection_sample_ps.dxbc")
set(WATER_STEREO_REFLECTION_SAMPLE_HEADER
  "${GENERATED_SHADER_DIR}/gpfix_water_reflection_sample_ps.h")
set(FAR_WATER_STEREO_REFLECTION_SAMPLE_BINARY
  "${GENERATED_SHADER_DIR}/gpfix_far_water_reflection_sample_ps.dxbc")
set(FAR_WATER_STEREO_REFLECTION_SAMPLE_HEADER
  "${GENERATED_SHADER_DIR}/gpfix_far_water_reflection_sample_ps.h")
set(WATER_STEREO_REFLECTION_DIRECTION_BINARY
  "${GENERATED_SHADER_DIR}/gpfix_water_reflection_direction_ps.dxbc")
set(WATER_STEREO_REFLECTION_DIRECTION_HEADER
  "${GENERATED_SHADER_DIR}/gpfix_water_reflection_direction_ps.h")
set(WATER_STEREO_REFLECTION_PRESENT_BINARY
  "${GENERATED_SHADER_DIR}/gpfix_water_reflection_present_ps.dxbc")
set(WATER_STEREO_REFLECTION_PRESENT_HEADER
  "${GENERATED_SHADER_DIR}/gpfix_water_reflection_present_ps.h")
set(WATER_STEREO_REFLECTION_BLEND_BINARY
  "${GENERATED_SHADER_DIR}/gpfix_water_reflection_blend_ps.dxbc")
set(WATER_STEREO_REFLECTION_BLEND_HEADER
  "${GENERATED_SHADER_DIR}/gpfix_water_reflection_blend_ps.h")

find_program(FXC_EXECUTABLE
  NAMES fxc.exe fxc
  HINTS
    "C:/Program Files (x86)/Windows Kits/10/bin/10.0.22621.0/x64"
  REQUIRED)

function(gpfix_compile_gtao_shader target_name source_name symbol_name)
  set(shader_source "${ROOT_DIR}/shaders/${source_name}")
  set(shader_binary "${GENERATED_SHADER_DIR}/${symbol_name}.dxbc")
  set(shader_header "${GENERATED_SHADER_DIR}/${symbol_name}.h")
  add_custom_command(
    OUTPUT "${shader_binary}" "${shader_header}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${GENERATED_SHADER_DIR}"
    COMMAND "${FXC_EXECUTABLE}"
      /nologo /T cs_5_0 /E main /O3 /Ges
      "/I${ROOT_DIR}/shaders"
      "/Fo${shader_binary}"
      "/Fh${shader_header}"
      "/Vn${symbol_name}"
      "${shader_source}"
    DEPENDS
      "${shader_source}"
      "${GTAO_PIPELINE_COMMON_SOURCE}"
      "${GTAO_NOTICE_FILE}"
    COMMENT "Compiling standalone GTAO pass ${target_name}"
    VERBATIM)
  set("${target_name}_SOURCE" "${shader_source}" PARENT_SCOPE)
  set("${target_name}_HEADER" "${shader_header}" PARENT_SCOPE)
endfunction()

gpfix_compile_gtao_shader(
  GTAO_EVALUATE GtaoEvaluateCS.hlsl gpfix_gtao_evaluate_cs)
gpfix_compile_gtao_shader(
  GTAO_TEMPORAL GtaoTemporalCS.hlsl gpfix_gtao_temporal_cs)
gpfix_compile_gtao_shader(
  GTAO_DENOISE_H GtaoDenoiseHCS.hlsl gpfix_gtao_denoise_h_cs)
gpfix_compile_gtao_shader(
  GTAO_DENOISE_V GtaoDenoiseVCS.hlsl gpfix_gtao_denoise_v_cs)
gpfix_compile_gtao_shader(
  GTAO_DOWNSAMPLE GtaoDownsampleCS.hlsl gpfix_gtao_downsample_cs)
gpfix_compile_gtao_shader(
  GTAO_STEREO_SYNC GtaoStereoSyncCS.hlsl gpfix_gtao_stereo_sync_cs)
gpfix_compile_gtao_shader(
  GTAO_PACK GtaoPackCS.hlsl gpfix_gtao_pack_cs)

add_custom_command(
  OUTPUT "${SAO_BLUR_SHADER_BINARY}" "${SAO_BLUR_SHADER_HEADER}"
  COMMAND "${CMAKE_COMMAND}" -E make_directory "${GENERATED_SHADER_DIR}"
  COMMAND "${FXC_EXECUTABLE}"
    /nologo /T cs_5_0 /E main /O3 /Ges
    "/Fo${SAO_BLUR_SHADER_BINARY}"
    "/Fh${SAO_BLUR_SHADER_HEADER}"
    /Vngpfix_sao_blur_h_cs
    "${SAO_BLUR_SHADER_SOURCE}"
  COMMAND "${CMAKE_COMMAND}"
    "-DFXC_EXECUTABLE=${FXC_EXECUTABLE}"
    "-DSHADER_BINARY=${SAO_BLUR_SHADER_BINARY}"
    "-DSHADER_SOURCE=${SAO_BLUR_SHADER_SOURCE}"
    -P "${ROOT_DIR}/cmake/VerifySaoShader.cmake"
  DEPENDS
    "${SAO_BLUR_SHADER_SOURCE}"
    "${ROOT_DIR}/cmake/VerifySaoShader.cmake"
  COMMENT "Compiling and verifying seam-aware FO4VR SAO blur"
  VERBATIM)

add_custom_command(
  OUTPUT "${SAO_RAW_SHADER_BINARY}" "${SAO_RAW_SHADER_HEADER}"
  COMMAND "${CMAKE_COMMAND}" -E make_directory "${GENERATED_SHADER_DIR}"
  COMMAND "${FXC_EXECUTABLE}"
    /nologo /T cs_5_0 /E main /O3 /Ges
    "/Fo${SAO_RAW_SHADER_BINARY}"
    "/Fh${SAO_RAW_SHADER_HEADER}"
    /Vngpfix_sao_raw_ao_cs
    "${SAO_RAW_SHADER_SOURCE}"
  COMMAND "${CMAKE_COMMAND}"
    "-DFXC_EXECUTABLE=${FXC_EXECUTABLE}"
    "-DSHADER_BINARY=${SAO_RAW_SHADER_BINARY}"
    "-DSHADER_SOURCE=${SAO_RAW_SHADER_SOURCE}"
    -P "${ROOT_DIR}/cmake/VerifySaoRawAoShader.cmake"
  DEPENDS
    "${SAO_RAW_SHADER_SOURCE}"
    "${ROOT_DIR}/cmake/VerifySaoRawAoShader.cmake"
  COMMENT "Compiling and verifying stereo-correct FO4VR raw SAO"
  VERBATIM)

add_custom_command(
  OUTPUT "${HBAO_RAW_SHADER_BINARY}" "${HBAO_RAW_SHADER_HEADER}"
  COMMAND "${CMAKE_COMMAND}" -E make_directory "${GENERATED_SHADER_DIR}"
  COMMAND "${FXC_EXECUTABLE}"
    /nologo /T cs_5_0 /E main /O3 /Ges
    "/Fo${HBAO_RAW_SHADER_BINARY}"
    "/Fh${HBAO_RAW_SHADER_HEADER}"
    /Vngpfix_hbao_raw_ao_cs
    "${HBAO_RAW_SHADER_SOURCE}"
  COMMAND "${CMAKE_COMMAND}"
    "-DFXC_EXECUTABLE=${FXC_EXECUTABLE}"
    "-DSHADER_BINARY=${HBAO_RAW_SHADER_BINARY}"
    "-DSHADER_SOURCE=${HBAO_RAW_SHADER_SOURCE}"
    -P "${ROOT_DIR}/cmake/VerifyHbaoRawAoShader.cmake"
  DEPENDS
    "${HBAO_RAW_SHADER_SOURCE}"
    "${ROOT_DIR}/cmake/VerifyHbaoRawAoShader.cmake"
  COMMENT "Compiling and verifying stereo horizon-based AO"
  VERBATIM)

add_custom_command(
  OUTPUT "${SSLR_BLUR_SHADER_BINARY}" "${SSLR_BLUR_SHADER_HEADER}"
  COMMAND "${CMAKE_COMMAND}" -E make_directory "${GENERATED_SHADER_DIR}"
  COMMAND "${FXC_EXECUTABLE}"
    /nologo /T vs_5_0 /E main /O3 /Ges
    "/Fo${SSLR_BLUR_SHADER_BINARY}"
    "/Fh${SSLR_BLUR_SHADER_HEADER}"
    /Vngpfix_sslr_blur_h_vs
    "${SSLR_BLUR_SHADER_SOURCE}"
  COMMAND "${CMAKE_COMMAND}"
    "-DFXC_EXECUTABLE=${FXC_EXECUTABLE}"
    "-DSHADER_BINARY=${SSLR_BLUR_SHADER_BINARY}"
    "-DSHADER_SOURCE=${SSLR_BLUR_SHADER_SOURCE}"
    -P "${ROOT_DIR}/cmake/VerifySslrBlurShader.cmake"
  DEPENDS
    "${SSLR_BLUR_SHADER_SOURCE}"
    "${ROOT_DIR}/cmake/VerifySslrBlurShader.cmake"
  COMMENT "Compiling and verifying eye-isolated FO4VR SSLR blur"
  VERBATIM)

add_custom_command(
  OUTPUT "${SSLR_PREPASS_SHADER_BINARY}" "${SSLR_PREPASS_SHADER_HEADER}"
  COMMAND "${CMAKE_COMMAND}" -E make_directory "${GENERATED_SHADER_DIR}"
  COMMAND "${FXC_EXECUTABLE}"
    /nologo /T ps_5_0 /E main /O3 /Ges
    "/Fo${SSLR_PREPASS_SHADER_BINARY}"
    "/Fh${SSLR_PREPASS_SHADER_HEADER}"
    /Vngpfix_sslr_prepass_ps
    "${SSLR_PREPASS_SHADER_SOURCE}"
  COMMAND "${CMAKE_COMMAND}"
    "-DFXC_EXECUTABLE=${FXC_EXECUTABLE}"
    "-DSHADER_BINARY=${SSLR_PREPASS_SHADER_BINARY}"
    "-DSHADER_SOURCE=${SSLR_PREPASS_SHADER_SOURCE}"
    -P "${ROOT_DIR}/cmake/VerifySslrPrepassShader.cmake"
  DEPENDS
    "${SSLR_PREPASS_SHADER_SOURCE}"
    "${ROOT_DIR}/cmake/VerifySslrPrepassShader.cmake"
  COMMENT "Compiling and verifying per-eye FO4VR SSLR prepass"
  VERBATIM)

add_custom_command(
  OUTPUT "${SSLR_RAYTRACE_SHADER_BINARY}" "${SSLR_RAYTRACE_SHADER_HEADER}"
  COMMAND "${CMAKE_COMMAND}" -E make_directory "${GENERATED_SHADER_DIR}"
  COMMAND "${FXC_EXECUTABLE}"
    /nologo /T ps_5_0 /E main /O3 /Ges
    "/Fo${SSLR_RAYTRACE_SHADER_BINARY}"
    "/Fh${SSLR_RAYTRACE_SHADER_HEADER}"
    /Vngpfix_sslr_raytrace_ps
    "${SSLR_RAYTRACE_SHADER_SOURCE}"
  COMMAND "${CMAKE_COMMAND}"
    "-DFXC_EXECUTABLE=${FXC_EXECUTABLE}"
    "-DSHADER_BINARY=${SSLR_RAYTRACE_SHADER_BINARY}"
    "-DSHADER_SOURCE=${SSLR_RAYTRACE_SHADER_SOURCE}"
    -P "${ROOT_DIR}/cmake/VerifySslrViewSpaceRaytraceShader.cmake"
  DEPENDS
    "${SSLR_RAYTRACE_SHADER_SOURCE}"
    "${ROOT_DIR}/cmake/VerifySslrViewSpaceRaytraceShader.cmake"
  COMMENT "Compiling and verifying view-space FO4VR SSLR raytrace"
  VERBATIM)

add_custom_command(
  OUTPUT
    "${WATER_STEREO_REFLECTION_PRESENT_BINARY}"
    "${WATER_STEREO_REFLECTION_PRESENT_HEADER}"
  COMMAND "${CMAKE_COMMAND}" -E make_directory "${GENERATED_SHADER_DIR}"
  COMMAND "${FXC_EXECUTABLE}"
    /nologo /T ps_5_0 /E PresentWaterDiagnosticPS /O3 /Ges /WX
    "/Fo${WATER_STEREO_REFLECTION_PRESENT_BINARY}"
    "/Fh${WATER_STEREO_REFLECTION_PRESENT_HEADER}"
    /Vngpfix_water_reflection_present_ps
    "${WATER_STEREO_REFLECTION_SHADER_SOURCE}"
  DEPENDS "${WATER_STEREO_REFLECTION_SHADER_SOURCE}"
  COMMENT "Compiling final water diagnostic presentation template"
  VERBATIM)

add_custom_command(
  OUTPUT
    "${WATER_STEREO_REFLECTION_DIRECTION_BINARY}"
    "${WATER_STEREO_REFLECTION_DIRECTION_HEADER}"
  COMMAND "${CMAKE_COMMAND}" -E make_directory "${GENERATED_SHADER_DIR}"
  COMMAND "${FXC_EXECUTABLE}"
    /nologo /T ps_5_0 /E VisualizeWaterReflectionDirectionPS /O3 /Ges /WX
    "/Fo${WATER_STEREO_REFLECTION_DIRECTION_BINARY}"
    "/Fh${WATER_STEREO_REFLECTION_DIRECTION_HEADER}"
    /Vngpfix_water_reflection_direction_ps
    "${WATER_STEREO_REFLECTION_SHADER_SOURCE}"
  DEPENDS "${WATER_STEREO_REFLECTION_SHADER_SOURCE}"
  COMMENT "Compiling water reflected-direction diagnostic template"
  VERBATIM)

add_custom_command(
  OUTPUT
    "${SSLR_WORLD_RADIANCE_SHADER_BINARY}"
    "${SSLR_WORLD_RADIANCE_SHADER_HEADER}"
  COMMAND "${CMAKE_COMMAND}" -E make_directory "${GENERATED_SHADER_DIR}"
  COMMAND "${FXC_EXECUTABLE}"
    /nologo /T cs_5_0 /E main /O3 /Ges
    "/Fo${SSLR_WORLD_RADIANCE_SHADER_BINARY}"
    "/Fh${SSLR_WORLD_RADIANCE_SHADER_HEADER}"
    /Vngpfix_sslr_world_radiance_cs
    "${SSLR_WORLD_RADIANCE_SHADER_SOURCE}"
  COMMAND "${CMAKE_COMMAND}"
    "-DFXC_EXECUTABLE=${FXC_EXECUTABLE}"
    "-DSHADER_BINARY=${SSLR_WORLD_RADIANCE_SHADER_BINARY}"
    "-DSHADER_SOURCE=${SSLR_WORLD_RADIANCE_SHADER_SOURCE}"
    "-DRUNTIME_SOURCE=${SSLR_WORLD_RADIANCE_SOURCE}"
    "-DSTATE_SOURCE=${COMPUTE_STATE_SCOPE_SOURCE}"
    -P "${ROOT_DIR}/cmake/VerifySslrWorldRadiance.cmake"
  DEPENDS
    "${SSLR_WORLD_RADIANCE_SHADER_SOURCE}"
    "${SSLR_WORLD_RADIANCE_SOURCE}"
    "${COMPUTE_STATE_SCOPE_SOURCE}"
    "${ROOT_DIR}/cmake/VerifySslrWorldRadiance.cmake"
  COMMENT "Compiling and verifying standalone SSLR world radiance"
  VERBATIM)

add_custom_command(
  OUTPUT
    "${WATER_STEREO_REFLECTION_SAMPLE_BINARY}"
    "${WATER_STEREO_REFLECTION_SAMPLE_HEADER}"
  COMMAND "${CMAKE_COMMAND}" -E make_directory "${GENERATED_SHADER_DIR}"
  COMMAND "${FXC_EXECUTABLE}"
    /nologo /T ps_5_0 /E RaytraceWaterReflectionPS /O3 /Ges /WX
    "/Fo${WATER_STEREO_REFLECTION_SAMPLE_BINARY}"
    "/Fh${WATER_STEREO_REFLECTION_SAMPLE_HEADER}"
    /Vngpfix_water_reflection_sample_ps
    "${WATER_STEREO_REFLECTION_SHADER_SOURCE}"
  DEPENDS "${WATER_STEREO_REFLECTION_SHADER_SOURCE}"
  COMMENT "Compiling per-eye native water reflection raytrace template"
  VERBATIM)

add_custom_command(
  OUTPUT
    "${FAR_WATER_STEREO_REFLECTION_SAMPLE_BINARY}"
    "${FAR_WATER_STEREO_REFLECTION_SAMPLE_HEADER}"
  COMMAND "${CMAKE_COMMAND}" -E make_directory "${GENERATED_SHADER_DIR}"
  COMMAND "${FXC_EXECUTABLE}"
    /nologo /T ps_5_0 /E RaytraceFarWaterReflectionPS /O3 /Ges /WX
    "/Fo${FAR_WATER_STEREO_REFLECTION_SAMPLE_BINARY}"
    "/Fh${FAR_WATER_STEREO_REFLECTION_SAMPLE_HEADER}"
    /Vngpfix_far_water_reflection_sample_ps
    "${WATER_STEREO_REFLECTION_SHADER_SOURCE}"
  DEPENDS "${WATER_STEREO_REFLECTION_SHADER_SOURCE}"
  COMMENT "Compiling per-eye far-water reflection raytrace template"
  VERBATIM)

add_custom_command(
  OUTPUT
    "${WATER_STEREO_REFLECTION_BLEND_BINARY}"
    "${WATER_STEREO_REFLECTION_BLEND_HEADER}"
  COMMAND "${CMAKE_COMMAND}" -E make_directory "${GENERATED_SHADER_DIR}"
  COMMAND "${FXC_EXECUTABLE}"
    /nologo /T ps_5_0 /E BlendWaterReflectionPS /O3 /Ges /WX
    "/Fo${WATER_STEREO_REFLECTION_BLEND_BINARY}"
    "/Fh${WATER_STEREO_REFLECTION_BLEND_HEADER}"
    /Vngpfix_water_reflection_blend_ps
    "${WATER_STEREO_REFLECTION_SHADER_SOURCE}"
  DEPENDS "${WATER_STEREO_REFLECTION_SHADER_SOURCE}"
  COMMENT "Compiling native water reflection blend template"
  VERBATIM)

add_custom_target(WaterStereoReflectionTemplates
  DEPENDS
    "${WATER_STEREO_REFLECTION_SAMPLE_BINARY}"
    "${WATER_STEREO_REFLECTION_SAMPLE_HEADER}"
    "${FAR_WATER_STEREO_REFLECTION_SAMPLE_BINARY}"
    "${FAR_WATER_STEREO_REFLECTION_SAMPLE_HEADER}"
    "${WATER_STEREO_REFLECTION_DIRECTION_BINARY}"
    "${WATER_STEREO_REFLECTION_DIRECTION_HEADER}"
    "${WATER_STEREO_REFLECTION_PRESENT_BINARY}"
    "${WATER_STEREO_REFLECTION_PRESENT_HEADER}"
    "${WATER_STEREO_REFLECTION_BLEND_BINARY}"
    "${WATER_STEREO_REFLECTION_BLEND_HEADER}")

add_custom_target(VerifyWaterStereoReflection ALL
  COMMAND "${CMAKE_COMMAND}"
    "-DFXC_EXECUTABLE=${FXC_EXECUTABLE}"
    "-DSAMPLE_BINARY=${WATER_STEREO_REFLECTION_SAMPLE_BINARY}"
    "-DFAR_SAMPLE_BINARY=${FAR_WATER_STEREO_REFLECTION_SAMPLE_BINARY}"
    "-DDIRECTION_BINARY=${WATER_STEREO_REFLECTION_DIRECTION_BINARY}"
    "-DPRESENT_BINARY=${WATER_STEREO_REFLECTION_PRESENT_BINARY}"
    "-DBLEND_BINARY=${WATER_STEREO_REFLECTION_BLEND_BINARY}"
    "-DSHADER_SOURCE=${WATER_STEREO_REFLECTION_SHADER_SOURCE}"
    "-DTRANSFORMER_SOURCE=${WATER_SHADER_TRANSFORMER_SOURCE}"
    "-DFIX_SOURCE=${WATER_REFLECTION_FIX_SOURCE}"
    "-DPROBE_SOURCE=${PROBE_SOURCE}"
    -P "${ROOT_DIR}/cmake/VerifyWaterStereoReflection.cmake"
  DEPENDS WaterStereoReflectionTemplates
  COMMENT "Verifying per-eye native water reflection raytrace"
  VERBATIM)

include("${ROOT_DIR}/cmake/VerifyProbeContract.cmake")
gpfix_verify_probe_contract("${PROBE_SOURCE}")
include("${ROOT_DIR}/cmake/VerifySslrRaytracePatch.cmake")
gpfix_verify_sslr_raytrace_patch("${SSLR_RAYTRACE_PATCH_SOURCE}")
include("${ROOT_DIR}/cmake/VerifySslrProductionMode.cmake")
gpfix_verify_sslr_production_mode("${SSLR_FIX_SOURCE}")
include("${ROOT_DIR}/cmake/VerifyReflectionCompositeIsolation.cmake")
gpfix_verify_reflection_composite_isolation(
  "${REFLECTION_COMPOSITE_FIX_HEADER}"
  "${REFLECTION_COMPOSITE_PATCH_SOURCE}")
include("${ROOT_DIR}/cmake/VerifyVisualFeatureContract.cmake")
gpfix_verify_visual_feature_contract(
  "${VISUAL_CONTROLLER_SOURCE}"
  "${PLUGIN_SOURCE}")
include("${ROOT_DIR}/cmake/VerifyFocusShadowCapture.cmake")
gpfix_verify_focus_shadow_capture(
  "${FOCUS_SHADOW_CAPTURE_HEADER}"
  "${FOCUS_SHADOW_CAPTURE_SOURCE}"
  "${PROBE_SOURCE}")
include("${ROOT_DIR}/cmake/VerifyFocusShadowResourceFix.cmake")
gpfix_verify_focus_shadow_resource_fix(
  "${FOCUS_SHADOW_RESOURCE_FIX_HEADER}"
  "${FOCUS_SHADOW_RESOURCE_FIX_SOURCE}"
  "${FOCUS_SHADOW_CAPTURE_SOURCE}"
  "${PROBE_SOURCE}")
include("${ROOT_DIR}/cmake/VerifyWorldFrustumFix.cmake")
gpfix_verify_world_frustum_fix(
  "${WORLD_FRUSTUM_FIX_HEADER}"
  "${WORLD_FRUSTUM_FIX_SOURCE}"
  "${VISUAL_CONTROLLER_SOURCE}"
  "${PROBE_SOURCE}")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  "${PLUGIN_SOURCE}"
  "${VISUAL_POLICY_HEADER}"
  "${VISUAL_POLICY_SOURCE}"
  "${VISUAL_CONTROLLER_HEADER}"
  "${VISUAL_CONTROLLER_SOURCE}"
  "${PROBE_SOURCE}"
  "${CATALOG_SOURCE}"
  "${SAO_FIX_SOURCE}"
  "${SSLR_RAYTRACE_PATCH_SOURCE}"
  "${SAO_BLUR_SHADER_SOURCE}"
  "${SAO_RAW_SHADER_SOURCE}"
  "${HBAO_RAW_SHADER_SOURCE}"
  "${ROOT_DIR}/cmake/VerifyHbaoRawAoShader.cmake"
  "${GTAO_PIPELINE_HEADER}"
  "${GTAO_PIPELINE_SOURCE}"
  "${GTAO_PIPELINE_COMMON_SOURCE}"
  "${GTAO_EVALUATE_SOURCE}"
  "${GTAO_TEMPORAL_SOURCE}"
  "${GTAO_DENOISE_H_SOURCE}"
  "${GTAO_DENOISE_V_SOURCE}"
  "${GTAO_DOWNSAMPLE_SOURCE}"
  "${GTAO_STEREO_SYNC_SOURCE}"
  "${GTAO_PACK_SOURCE}"
  "${GTAO_NOTICE_FILE}"
  "${SSLR_BLUR_SHADER_SOURCE}"
  "${SSLR_PREPASS_SHADER_SOURCE}"
  "${SSLR_RAYTRACE_SHADER_SOURCE}"
  "${SSLR_WORLD_RADIANCE_SHADER_SOURCE}"
  "${WATER_STEREO_REFLECTION_SHADER_SOURCE}"
  "${SSLR_WORLD_RADIANCE_HEADER}"
  "${SSLR_WORLD_RADIANCE_SOURCE}"
  "${COMPUTE_STATE_SCOPE_HEADER}"
  "${COMPUTE_STATE_SCOPE_SOURCE}"
  "${SOURCE_DIR}/fixes/SaoFix.h"
  "${SOURCE_DIR}/fixes/SslrFix.h"
  "${SOURCE_DIR}/fixes/SslrFix.cpp"
  "${REFLECTION_COMPOSITE_FIX_HEADER}"
  "${REFLECTION_COMPOSITE_FIX_SOURCE}"
  "${REFLECTION_COMPOSITE_PATCH_SOURCE}"
  "${FOCUS_SHADOW_CAPTURE_HEADER}"
  "${FOCUS_SHADOW_CAPTURE_SOURCE}"
  "${FOCUS_SHADOW_RESOURCE_FIX_HEADER}"
  "${FOCUS_SHADOW_RESOURCE_FIX_SOURCE}"
  "${WORLD_FRUSTUM_FIX_HEADER}"
  "${WORLD_FRUSTUM_FIX_SOURCE}"
  "${WATER_SHADER_TRANSFORMER_HEADER}"
  "${WATER_SHADER_TRANSFORMER_SOURCE}"
  "${WATER_REFLECTION_FIX_HEADER}"
  "${WATER_REFLECTION_FIX_SOURCE}"
  "${SOURCE_DIR}/fixes/ReflectionCompositePatch.h"
  "${SOURCE_DIR}/fixes/DxbcChecksum.h"
  "${SOURCE_DIR}/fixes/SslrRaytracePatch.h"
  "${ROOT_DIR}/cmake/VerifyProbeContract.cmake"
  "${ROOT_DIR}/cmake/VerifySslrRaytracePatch.cmake"
  "${ROOT_DIR}/cmake/VerifySaoShader.cmake"
  "${ROOT_DIR}/cmake/VerifySaoRawAoShader.cmake"
  "${ROOT_DIR}/cmake/VerifySslrBlurShader.cmake"
  "${ROOT_DIR}/cmake/VerifySslrPrepassShader.cmake"
  "${ROOT_DIR}/cmake/VerifySslrViewSpaceRaytraceShader.cmake"
  "${ROOT_DIR}/cmake/VerifySslrWorldRadiance.cmake"
  "${ROOT_DIR}/cmake/VerifySslrProductionMode.cmake"
  "${ROOT_DIR}/cmake/VerifyReflectionCompositeIsolation.cmake"
  "${ROOT_DIR}/cmake/VerifyVisualFeatureContract.cmake"
  "${ROOT_DIR}/cmake/VerifyFocusShadowCapture.cmake")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  "${ROOT_DIR}/cmake/VerifyFocusShadowResourceFix.cmake")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  "${ROOT_DIR}/cmake/VerifyWorldFrustumFix.cmake")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  "${ROOT_DIR}/cmake/VerifyWaterStereoReflection.cmake")

add_custom_target(VerifyProbeContract ALL
  COMMAND "${CMAKE_COMMAND}"
    "-DPROBE_SOURCE=${PROBE_SOURCE}"
    -P "${ROOT_DIR}/cmake/VerifyProbeContract.cmake"
  COMMENT "Verifying D3D11 observation and replacement safety contract"
  VERBATIM)
add_custom_target(VerifySslrRaytracePatch ALL
  COMMAND "${CMAKE_COMMAND}"
    "-DSSLR_RAYTRACE_PATCH_SOURCE=${SSLR_RAYTRACE_PATCH_SOURCE}"
    -P "${ROOT_DIR}/cmake/VerifySslrRaytracePatch.cmake"
  COMMENT "Verifying exact-identity SSLR raytrace patch contract"
  VERBATIM)
add_custom_target(VerifySslrProductionMode ALL
  COMMAND "${CMAKE_COMMAND}"
    "-DSSLR_FIX_SOURCE=${SSLR_FIX_SOURCE}"
    -P "${ROOT_DIR}/cmake/VerifySslrProductionMode.cmake"
  COMMENT "Verifying corrected production SSLR mode"
  VERBATIM)
add_custom_target(VerifyReflectionCompositeIsolation ALL
  COMMAND "${CMAKE_COMMAND}"
    "-DREFLECTION_COMPOSITE_FIX_HEADER=${REFLECTION_COMPOSITE_FIX_HEADER}"
    "-DREFLECTION_COMPOSITE_PATCH_SOURCE=${REFLECTION_COMPOSITE_PATCH_SOURCE}"
    -P "${ROOT_DIR}/cmake/VerifyReflectionCompositeIsolation.cmake"
  COMMENT "Verifying reloaded surface-anchored DFComposite family"
  VERBATIM)
add_custom_target(VerifyVisualFeatureContract ALL
  COMMAND "${CMAKE_COMMAND}"
    "-DVISUAL_CONTROLLER_SOURCE=${VISUAL_CONTROLLER_SOURCE}"
    "-DLOADER_SOURCE=${PLUGIN_SOURCE}"
    -P "${ROOT_DIR}/cmake/VerifyVisualFeatureContract.cmake"
  COMMENT "Verifying FO4VR visual feature ownership contract"
  VERBATIM)
add_custom_target(VerifyFocusShadowCapture ALL
  COMMAND "${CMAKE_COMMAND}"
    "-DFOCUS_SHADOW_CAPTURE_HEADER=${FOCUS_SHADOW_CAPTURE_HEADER}"
    "-DFOCUS_SHADOW_CAPTURE_SOURCE=${FOCUS_SHADOW_CAPTURE_SOURCE}"
    "-DPROBE_SOURCE=${PROBE_SOURCE}"
    -P "${ROOT_DIR}/cmake/VerifyFocusShadowCapture.cmake"
  COMMENT "Verifying bounded exact-identity focus-shadow capture"
  VERBATIM)
add_custom_target(VerifyFocusShadowResourceFix ALL
  COMMAND "${CMAKE_COMMAND}"
    "-DFOCUS_SHADOW_RESOURCE_FIX_HEADER=${FOCUS_SHADOW_RESOURCE_FIX_HEADER}"
    "-DFOCUS_SHADOW_RESOURCE_FIX_SOURCE=${FOCUS_SHADOW_RESOURCE_FIX_SOURCE}"
    "-DFOCUS_SHADOW_CAPTURE_SOURCE=${FOCUS_SHADOW_CAPTURE_SOURCE}"
    "-DPROBE_SOURCE=${PROBE_SOURCE}"
    -P "${ROOT_DIR}/cmake/VerifyFocusShadowResourceFix.cmake"
  COMMENT "Verifying exact focus-shadow resource correction"
  VERBATIM)
add_custom_target(VerifyWorldFrustumFix ALL
  COMMAND "${CMAKE_COMMAND}"
    "-DWORLD_FRUSTUM_FIX_HEADER=${WORLD_FRUSTUM_FIX_HEADER}"
    "-DWORLD_FRUSTUM_FIX_SOURCE=${WORLD_FRUSTUM_FIX_SOURCE}"
    "-DVISUAL_CONTROLLER_SOURCE=${VISUAL_CONTROLLER_SOURCE}"
    "-DPROBE_SOURCE=${PROBE_SOURCE}"
    -P "${ROOT_DIR}/cmake/VerifyWorldFrustumFix.cmake"
  COMMENT "Verifying synchronized main-world far-plane correction"
  VERBATIM)
add_compile_definitions(_CRT_SECURE_NO_WARNINGS)
set(CMAKE_INTERPROCEDURAL_OPTIMIZATION OFF)
set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_DEBUG OFF)
set(F4SE_SUPPORT_XBYAK ON CACHE BOOL "" FORCE)
set(ENABLE_FALLOUT_NG OFF CACHE BOOL "" FORCE)
set(ENABLE_FALLOUT_F4 OFF CACHE BOOL "" FORCE)
set(ENABLE_FALLOUT_VR ON CACHE BOOL "" FORCE)

add_subdirectory(
  "${COMMON_LIB_F4VR_PATH_SELECTED}"
  "CommonLibF4"
  EXCLUDE_FROM_ALL)

find_package(minhook CONFIG REQUIRED)
find_package(spdlog CONFIG REQUIRED)

add_library(${PROJECT_NAME} SHARED
  "${SOURCE_DIR}/PCH.h"
  "${PLUGIN_SOURCE}"
  "${VISUAL_POLICY_HEADER}"
  "${VISUAL_POLICY_SOURCE}"
  "${VISUAL_CONTROLLER_HEADER}"
  "${VISUAL_CONTROLLER_SOURCE}"
  "${SOURCE_DIR}/exports.def"
  "${CATALOG_SOURCE}"
  "${SOURCE_DIR}/diagnostics/ShaderCatalog.h"
  "${SAO_FIX_SOURCE}"
  "${SOURCE_DIR}/fixes/SaoFix.h"
  "${GTAO_PIPELINE_SOURCE}"
  "${GTAO_PIPELINE_HEADER}"
  "${REFLECTION_COMPOSITE_FIX_SOURCE}"
  "${REFLECTION_COMPOSITE_FIX_HEADER}"
  "${REFLECTION_COMPOSITE_PATCH_SOURCE}"
  "${SOURCE_DIR}/fixes/ReflectionCompositePatch.h"
  "${FOCUS_SHADOW_CAPTURE_SOURCE}"
  "${FOCUS_SHADOW_CAPTURE_HEADER}"
  "${SHADOW_PHASE0_PROFILER_SOURCE}"
  "${SHADOW_PHASE0_PROFILER_HEADER}"
  "${FOCUS_SHADOW_RESOURCE_FIX_SOURCE}"
  "${FOCUS_SHADOW_RESOURCE_FIX_HEADER}"
  "${WORLD_FRUSTUM_FIX_SOURCE}"
  "${WORLD_FRUSTUM_FIX_HEADER}"
  "${WATER_SHADER_TRANSFORMER_SOURCE}"
  "${WATER_SHADER_TRANSFORMER_HEADER}"
  "${WATER_REFLECTION_FIX_SOURCE}"
  "${WATER_REFLECTION_FIX_HEADER}"
  "${WATER_REFLECTION_RESOURCES_SOURCE}"
  "${WATER_REFLECTION_RESOURCES_HEADER}"
  "${SOURCE_DIR}/fixes/SslrFix.cpp"
  "${SOURCE_DIR}/fixes/SslrFix.h"
  "${SSLR_WORLD_RADIANCE_SOURCE}"
  "${SSLR_WORLD_RADIANCE_HEADER}"
  "${SOURCE_DIR}/fixes/DxbcChecksum.h"
  "${SSLR_RAYTRACE_PATCH_SOURCE}"
  "${SOURCE_DIR}/fixes/SslrRaytracePatch.h"
  "${SAO_BLUR_SHADER_HEADER}"
  "${SAO_RAW_SHADER_HEADER}"
  "${HBAO_RAW_SHADER_HEADER}"
  "${GTAO_EVALUATE_HEADER}"
  "${GTAO_TEMPORAL_HEADER}"
  "${GTAO_DENOISE_H_HEADER}"
  "${GTAO_DENOISE_V_HEADER}"
  "${GTAO_DOWNSAMPLE_HEADER}"
  "${GTAO_STEREO_SYNC_HEADER}"
  "${GTAO_PACK_HEADER}"
  "${GTAO_NOTICE_FILE}"
  "${SSLR_BLUR_SHADER_HEADER}"
  "${SSLR_PREPASS_SHADER_HEADER}"
  "${SSLR_RAYTRACE_SHADER_HEADER}"
  "${SSLR_WORLD_RADIANCE_SHADER_HEADER}"
  "${WATER_STEREO_REFLECTION_SAMPLE_HEADER}"
  "${FAR_WATER_STEREO_REFLECTION_SAMPLE_HEADER}"
  "${WATER_STEREO_REFLECTION_BLEND_HEADER}"
  "${PROBE_SOURCE}"
  "${SOURCE_DIR}/render/D3D11Probe.h"
  "${COMPUTE_STATE_SCOPE_SOURCE}"
  "${COMPUTE_STATE_SCOPE_HEADER}"
  "${SOURCE_DIR}/support/Logger.cpp"
  "${SOURCE_DIR}/support/Logger.h")
add_dependencies(${PROJECT_NAME}
  VerifyProbeContract VerifySslrRaytracePatch
  VerifySslrProductionMode
  VerifyReflectionCompositeIsolation
  VerifyVisualFeatureContract VerifyFocusShadowCapture)
add_dependencies(${PROJECT_NAME} VerifyFocusShadowResourceFix)
add_dependencies(${PROJECT_NAME} VerifyWorldFrustumFix)
add_dependencies(${PROJECT_NAME} WaterStereoReflectionTemplates)
add_dependencies(${PROJECT_NAME} VerifyWaterStereoReflection)
target_compile_features(${PROJECT_NAME} PRIVATE cxx_std_23)
target_compile_definitions(${PROJECT_NAME} PRIVATE
  UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX NOMMNOSOUND)
target_include_directories(${PROJECT_NAME} PRIVATE
  "${SOURCE_DIR}"
  "${GENERATED_SHADER_DIR}")
target_link_libraries(${PROJECT_NAME} PRIVATE
  CommonLibF4::CommonLibF4
  minhook::minhook
  spdlog::spdlog
  d3d11.lib
  dxgi.lib
  ole32.lib
  shell32.lib)
target_precompile_headers(${PROJECT_NAME} PRIVATE "${SOURCE_DIR}/PCH.h")
target_compile_options(${PROJECT_NAME} PRIVATE
  /sdl /utf-8 /Zi /permissive- /Zc:__cplusplus /Zc:preprocessor /W4
  "$<$<CONFIG:RELEASE>:/Zc:inline;/JMC-;/Ob3>")
target_link_options(${PROJECT_NAME} PRIVATE
  "/DEF:${SOURCE_DIR}/exports.def"
  "$<$<CONFIG:DEBUG>:/INCREMENTAL;/OPT:NOREF;/OPT:NOICF>"
  "$<$<CONFIG:RELEASE>:/INCREMENTAL:NO;/OPT:REF;/OPT:ICF;/DEBUG:FULL>")
string(REPLACE "/Ob2" "/Ob3" CMAKE_CXX_FLAGS_RELEASE
  "${CMAKE_CXX_FLAGS_RELEASE}")

add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
  COMMAND "${CMAKE_COMMAND}" -E make_directory
    "${ROOT_DIR}/package/F4SE/Plugins"
  COMMAND "${CMAKE_COMMAND}" -E copy
    "$<TARGET_FILE:${PROJECT_NAME}>"
    "${ROOT_DIR}/package/F4SE/Plugins/"
  COMMAND "${CMAKE_COMMAND}" -E copy
    "$<TARGET_PDB_FILE:${PROJECT_NAME}>"
    "${ROOT_DIR}/package/F4SE/Plugins/"
  COMMAND "${CMAKE_COMMAND}" -E copy_if_different
    "${GTAO_NOTICE_FILE}"
    "${ROOT_DIR}/package/F4SE/Plugins/GPFIX_GTAO_THIRD_PARTY_NOTICES.txt"
  COMMENT "Staging GPFIX in the local package")

option(POST_BUILD_COPY_PLUGIN "Copy GPFIX to a mod root." OFF)
set(COPY_PLUGIN_BASE_PATH "" CACHE STRING
  "Semicolon-separated GPFIX mod roots.")
if(POST_BUILD_COPY_PLUGIN)
  if(COPY_PLUGIN_BASE_PATH STREQUAL "")
    message(FATAL_ERROR
      "COPY_PLUGIN_BASE_PATH is required when deployment is enabled")
  endif()
  foreach(copy_path IN LISTS COPY_PLUGIN_BASE_PATH)
    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
      COMMAND "${CMAKE_COMMAND}" -E make_directory
        "${copy_path}/F4SE/Plugins"
      COMMAND "${CMAKE_COMMAND}" -E copy
        "$<TARGET_FILE:${PROJECT_NAME}>"
        "${copy_path}/F4SE/Plugins/"
      COMMAND "${CMAKE_COMMAND}" -E copy
        "$<TARGET_PDB_FILE:${PROJECT_NAME}>"
        "${copy_path}/F4SE/Plugins/"
      COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${GTAO_NOTICE_FILE}"
        "${copy_path}/F4SE/Plugins/GPFIX_GTAO_THIRD_PARTY_NOTICES.txt"
      COMMENT "Deploying GPFIX to '${copy_path}'")
  endforeach()
endif()

option(BUILD_GPFIX_TESTS "Build focused GPFIX regression tests." ON)
if(BUILD_GPFIX_TESTS)
  enable_testing()
  add_executable(GPFIXShaderCatalogTests
    "${ROOT_DIR}/tests/ShaderCatalogTests.cpp"
    "${CATALOG_SOURCE}"
    "${REFLECTION_COMPOSITE_PATCH_SOURCE}"
    "${SSLR_RAYTRACE_PATCH_SOURCE}")
  target_compile_features(GPFIXShaderCatalogTests PRIVATE cxx_std_23)
  target_include_directories(GPFIXShaderCatalogTests PRIVATE "${SOURCE_DIR}")
  target_compile_options(GPFIXShaderCatalogTests PRIVATE
    /sdl /utf-8 /permissive- /W4)
  add_test(NAME GPFIXShaderCatalogTests COMMAND GPFIXShaderCatalogTests)

  add_executable(GPFIXVisualFeaturePolicyTests
    "${ROOT_DIR}/tests/VisualFeaturePolicyTests.cpp"
    "${VISUAL_POLICY_SOURCE}")
  target_compile_features(GPFIXVisualFeaturePolicyTests PRIVATE cxx_std_23)
  target_include_directories(
    GPFIXVisualFeaturePolicyTests PRIVATE "${SOURCE_DIR}")
  target_compile_options(GPFIXVisualFeaturePolicyTests PRIVATE
    /sdl /utf-8 /permissive- /W4)
  add_test(
    NAME GPFIXVisualFeaturePolicyTests
    COMMAND GPFIXVisualFeaturePolicyTests)

  add_executable(GPFIXReflectionCompositePatchTool
    "${ROOT_DIR}/tests/ReflectionCompositePatchTool.cpp"
    "${REFLECTION_COMPOSITE_PATCH_SOURCE}")
  target_compile_features(
    GPFIXReflectionCompositePatchTool PRIVATE cxx_std_23)
  target_include_directories(
    GPFIXReflectionCompositePatchTool PRIVATE "${SOURCE_DIR}")
  target_compile_options(GPFIXReflectionCompositePatchTool PRIVATE
    /sdl /utf-8 /permissive- /W4)

  add_executable(GPFIXWaterReflectionPatchTool
    "${ROOT_DIR}/tests/WaterReflectionPatchTool.cpp"
    "${WATER_SHADER_TRANSFORMER_SOURCE}")
  add_dependencies(
    GPFIXWaterReflectionPatchTool WaterStereoReflectionTemplates)
  target_compile_features(
    GPFIXWaterReflectionPatchTool PRIVATE cxx_std_23)
  target_include_directories(
    GPFIXWaterReflectionPatchTool PRIVATE "${SOURCE_DIR}")
  target_compile_options(GPFIXWaterReflectionPatchTool PRIVATE
    /sdl /utf-8 /permissive- /W4)
  target_link_libraries(GPFIXWaterReflectionPatchTool PRIVATE d3d11.lib)

endif()

# Tests share build-fast but stay out of the default build, so building and deploying the
# plugin never compiles them. Build them with `--target build_tests`, then run ctest.
function(fo4dev_collect_targets directory result)
  get_property(targets DIRECTORY "${directory}" PROPERTY BUILDSYSTEM_TARGETS)
  get_property(children DIRECTORY "${directory}" PROPERTY SUBDIRECTORIES)
  foreach(child IN LISTS children)
    cmake_path(IS_PREFIX CMAKE_SOURCE_DIR "${child}" NORMALIZE child_is_ours)
    if(child_is_ours)
      fo4dev_collect_targets("${child}" child_targets)
      list(APPEND targets ${child_targets})
    endif()
  endforeach()
  set(${result} ${targets} PARENT_SCOPE)
endfunction()
fo4dev_collect_targets("${CMAKE_SOURCE_DIR}" fo4dev_targets)
add_custom_target(build_tests)
foreach(fo4dev_target IN LISTS fo4dev_targets)
  get_target_property(fo4dev_target_type ${fo4dev_target} TYPE)
  string(TOLOWER "${fo4dev_target}" fo4dev_target_name)
  if(fo4dev_target_name MATCHES "test" AND fo4dev_target_type MATCHES "^(EXECUTABLE|STATIC_LIBRARY|OBJECT_LIBRARY)$")
    set_target_properties(${fo4dev_target} PROPERTIES EXCLUDE_FROM_ALL TRUE)
    if(fo4dev_target_type STREQUAL "EXECUTABLE")
      add_dependencies(build_tests ${fo4dev_target})
    endif()
  endif()
endforeach()

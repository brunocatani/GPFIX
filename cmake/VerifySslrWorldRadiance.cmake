if(NOT DEFINED FXC_EXECUTABLE OR
    NOT DEFINED SHADER_BINARY OR
    NOT DEFINED SHADER_SOURCE OR
    NOT DEFINED RUNTIME_SOURCE OR
    NOT DEFINED STATE_SOURCE)
  message(FATAL_ERROR
    "VerifySslrWorldRadiance requires shader, runtime, and state inputs")
endif()
foreach(required_file IN ITEMS
    "${FXC_EXECUTABLE}" "${SHADER_BINARY}" "${SHADER_SOURCE}"
    "${RUNTIME_SOURCE}" "${STATE_SOURCE}")
  if(NOT EXISTS "${required_file}")
    message(FATAL_ERROR
      "SSLR world-radiance verification input is missing: ${required_file}")
  endif()
endforeach()

file(READ "${SHADER_SOURCE}" shader_source)
file(READ "${RUNTIME_SOURCE}" runtime_source)
file(READ "${STATE_SOURCE}" state_source)
foreach(required_text IN ITEMS
    "SourceRadiance : register(t0)"
    "SourceViewDepth : register(t1)"
    "PreviousRadiance : register(t2)"
    "PreviousValidity : register(t3)"
    "PreviousGeometry : register(t4)"
    "OutputRadiance : register(u0)"
    "OutputValidity : register(u1)"
    "OutputGeometry : register(u2)"
    "PointClampSampler : register(s1)"
    "WorldRadianceConstants : register(b11)"
    "Fo4VrSceneConstants : register(b12)"
    "viewDirection = float3("
    "projectionBase = 4u + eye * 4u"
    "clipDirection.xy / clipDirection.w"
    "float3(1.0f, -coordinate.y, -coordinate.x)"
    "float3(-1.0f, -coordinate.y, coordinate.x)"
    "float3(coordinate.x, 1.0f, coordinate.y)"
    "float3(coordinate.x, -1.0f, -coordinate.y)"
    "float3(coordinate.x, -coordinate.y, 1.0f)"
    "float3(-coordinate.x, -coordinate.y, -1.0f)"
    "HistoryAvailable"
    "HistoryDecay"
    "HistoryBlend"
    "TeleportDistance"
    "LocalTranslationStart"
    "LocalTranslationEnd"
    "AngularFadeTexels"
    "CurrentHitFullDistance"
    "CurrentHitZeroDistance"
    "CurrentHitMinimumConfidence"
    "static_assert(sizeof(UpdateConstants) == 64)"
    "geometryHistoryConfidence"
    "inverseProjectionBase = 32u + eye * 4u"
    "Scene[59u + eye].xyz"
    "combinedValidity"
    "blendedRadiance"
    "DXGI_FORMAT_R16G16B16A16_FLOAT"
    "DXGI_FORMAT_R32G32B32A32_FLOAT"
    "kCubeExtent = 128"
    "std::array<CubePair, 2> cubes"
    "ScopedComputeState restore"
    "applySuiteState"
    "runtime::sslrFullFixEnabled()"
    "ClearUnorderedAccessViewFloat"
    "PSGetShaderResources(0, 1, &sourceDepth)"
    "PSGetShaderResources(2, 1, &receiverDepth)"
    "PSGetShaderResources(3, 1, &sourceRadiance)"
    "PSGetConstantBuffers(12, 1, &sceneConstants)"
    "PSSetShaderResources("
    "context->Dispatch("
    "updateScreenHistory"
    "CopyResource("
    "screenHistory_.cameraConstants"
    "restore.restore()"
    "releaseRetainedState")
  string(FIND
    "${shader_source}\n${runtime_source}\n${state_source}"
    "${required_text}"
    found_at)
  if(found_at EQUAL -1)
    message(FATAL_ERROR
      "SSLR world-radiance contract regression: '${required_text}' is absent")
  endif()
endforeach()
foreach(forbidden_text IN ITEMS
    "context->Map("
    "context->GetData("
    "CopySubresourceRegion("
    "CreateQuery("
    "community_shaders::")
  string(FIND
    "${runtime_source}\n${state_source}"
    "${forbidden_text}"
    found_at)
  if(NOT found_at EQUAL -1)
    message(FATAL_ERROR
      "SSLR world-radiance hot path contains forbidden '${forbidden_text}'")
  endif()
endforeach()

file(SIZE "${SHADER_BINARY}" shader_size)
file(SHA256 "${SHADER_BINARY}" shader_sha256)
if(NOT shader_size EQUAL 15668 OR
    NOT shader_sha256 STREQUAL
      "9f6f6b73f1023d427e65eda65c91c610c75409aba9d91753726d4bec5baa3afc")
  message(FATAL_ERROR
    "Generated SSLR world-radiance shader identity changed: size=${shader_size}, sha256=${shader_sha256}")
endif()

execute_process(
  COMMAND "${FXC_EXECUTABLE}" /dumpbin /nologo "${SHADER_BINARY}"
  RESULT_VARIABLE dump_result
  OUTPUT_VARIABLE shader_assembly
  ERROR_VARIABLE dump_error)
if(NOT dump_result EQUAL 0)
  message(FATAL_ERROR
    "FXC could not disassemble SSLR world radiance: ${dump_error}")
endif()
foreach(required_pattern IN ITEMS
    "cs_5_0"
    "dcl_constantbuffer CB11\\[3\\]"
    "dcl_constantbuffer CB12\\[61\\]"
    "dcl_sampler s0"
    "dcl_sampler s1"
    "dcl_resource_texture2d.* t0"
    "dcl_resource_texture2d.* t1"
    "dcl_resource_texturecube.* t2"
    "dcl_resource_texturecube.* t3"
    "dcl_resource_texturecube.* t4"
    "dcl_uav_typed_texture2darray.* u0"
    "dcl_uav_typed_texture2darray.* u1"
    "dcl_uav_typed_texture2darray.* u2"
    "dcl_thread_group 8, 8, 1")
  if(NOT shader_assembly MATCHES "${required_pattern}")
    message(FATAL_ERROR
      "Generated SSLR world-radiance contract is missing '${required_pattern}'")
  endif()
endforeach()

message(STATUS
  "Verified standalone stereo SSLR world-radiance cube and bounded state transaction")

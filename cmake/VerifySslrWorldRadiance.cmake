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
    "OutputRadiance : register(u0)"
    "OutputValidity : register(u1)"
    "WorldRadianceConstants : register(b11)"
    "Fo4VrSceneConstants : register(b12)"
    "matrixBase = 63u + eye * 4u"
    "HistoryAvailable"
    "acceptCurrent = currentValidity > previousValidity"
    "selectedValidity"
    "selectedPremultipliedRadiance"
    "DXGI_FORMAT_R16G16B16A16_FLOAT"
    "kCubeExtent = 128"
    "static_assert(sizeof(UpdateConstants) == 16)"
    "std::array<CubePair, 2> cubes"
    "ScopedComputeState restore"
    "PSGetShaderResources(0, 1, &sourceDepth)"
    "PSGetShaderResources(3, 1, &sourceRadiance)"
    "PSGetConstantBuffers(12, 1, &sceneConstants)"
    "PSSetShaderResources("
    "context->Dispatch("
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
foreach(forbidden_shader_text IN ITEMS
    "HistoryDecay"
    "HistoryBlend")
  string(FIND "${shader_source}" "${forbidden_shader_text}" found_at)
  if(NOT found_at EQUAL -1)
    message(FATAL_ERROR
      "SSLR stationary world-radiance contract contains forbidden '${forbidden_shader_text}'")
  endif()
endforeach()
foreach(forbidden_text IN ITEMS
    "context->Map("
    "context->GetData("
    "CopyResource("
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
if(NOT shader_size EQUAL 5888 OR
    NOT shader_sha256 STREQUAL
      "e66f44ee0254285e6524f9b119bf1a640594baa80b12655558b00c150fbb7022")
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
    "dcl_constantbuffer CB11\\[1\\]"
    "dcl_constantbuffer CB12\\[71\\]"
    "dcl_sampler s0"
    "dcl_resource_texture2d.* t0"
    "dcl_resource_texture2d.* t1"
    "dcl_resource_texturecube.* t2"
    "dcl_resource_texturecube.* t3"
    "dcl_uav_typed_texture2darray.* u0"
    "dcl_uav_typed_texture2darray.* u1"
    "dcl_thread_group 8, 8, 1")
  if(NOT shader_assembly MATCHES "${required_pattern}")
    message(FATAL_ERROR
      "Generated SSLR world-radiance contract is missing '${required_pattern}'")
  endif()
endforeach()

message(STATUS
  "Verified standalone stereo SSLR world-radiance cube and bounded state transaction")

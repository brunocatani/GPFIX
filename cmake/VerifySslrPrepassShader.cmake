if(NOT DEFINED FXC_EXECUTABLE OR
    NOT DEFINED SHADER_BINARY OR
    NOT DEFINED SHADER_SOURCE)
  message(FATAL_ERROR
    "VerifySslrPrepassShader requires FXC_EXECUTABLE, SHADER_BINARY, and SHADER_SOURCE")
endif()
foreach(required_file IN ITEMS
    "${FXC_EXECUTABLE}" "${SHADER_BINARY}" "${SHADER_SOURCE}")
  if(NOT EXISTS "${required_file}")
    message(FATAL_ERROR
      "SSLR prepass verification input is missing: ${required_file}")
  endif()
endforeach()

file(READ "${SHADER_SOURCE}" shader_source)
foreach(required_text IN ITEMS
    "depth <= 0.01f"
    "input.uv.x >= 0.5f"
    "eyeMatrixOffset = rightEye ? 4u : 0u"
    "eyeLocalX = (input.uv.x - (rightEye ? 0.5f : 0.0f)) * 2.0f"
    "eyeLocalEndpoint.x * 0.5f + (rightEye ? 0.5f : 0.0f)"
    "reflected.z > 0.05f"
    "reflected * 1000.0f")
  string(FIND "${shader_source}" "${required_text}" found_at)
  if(found_at EQUAL -1)
    message(FATAL_ERROR
      "SSLR prepass stereo source regression: '${required_text}' is absent")
  endif()
endforeach()
string(FIND
  "${shader_source}"
  "reflected.z > SslrParams[1].y"
  stock_gate_at)
if(NOT stock_gate_at EQUAL -1)
  message(FATAL_ERROR
    "SSLR angular-gate A/B regression: the stock dynamic threshold remains")
endif()

file(SIZE "${SHADER_BINARY}" shader_size)
file(SHA256 "${SHADER_BINARY}" shader_sha256)
if(NOT shader_size EQUAL 4156 OR
    NOT shader_sha256 STREQUAL
      "64709ea4a9bd4a41865e51ce6a0370794697c7b0497574a9321a114c81be45be")
  message(FATAL_ERROR
    "Generated SSLR prepass identity changed: size=${shader_size}, sha256=${shader_sha256}")
endif()

execute_process(
  COMMAND "${FXC_EXECUTABLE}" /dumpbin /nologo "${SHADER_BINARY}"
  RESULT_VARIABLE dump_result
  OUTPUT_VARIABLE shader_assembly
  ERROR_VARIABLE dump_error)
if(NOT dump_result EQUAL 0)
  message(FATAL_ERROR
    "FXC could not disassemble the generated SSLR prepass: ${dump_error}")
endif()

foreach(required_pattern IN ITEMS
    "ps_5_0"
    "dcl_constantbuffer CB0\\[3\\]"
    "dcl_constantbuffer CB12\\[48\\], dynamicIndexed"
    "dcl_sampler s0"
    "dcl_sampler s1"
    "dcl_sampler s2"
    "dcl_resource_texture2d.* t0"
    "dcl_resource_texture2d.* t1"
    "dcl_resource_texture2d.* t2"
    "dcl_input_ps linear v1.xy"
    "dcl_output o0.xy"
    "dcl_output o1.xyzw"
    "sample_l_indexable.*t0.yzxw"
    "lt [^\n]*l\\(0.050000\\)"
    "mad r0.x, r0.y, l\\(0.500000\\), r3.y")
  if(NOT shader_assembly MATCHES "${required_pattern}")
    message(FATAL_ERROR
      "Generated SSLR prepass contract is missing '${required_pattern}'")
  endif()
endforeach()
foreach(forbidden_pattern IN ITEMS
    "dcl_sampler s[3-9]"
    "dcl_resource_[^\n]* t[3-9]"
    "dcl_uav"
    "dcl_constantbuffer CB1\\[")
  if(shader_assembly MATCHES "${forbidden_pattern}")
    message(FATAL_ERROR
      "Generated SSLR prepass contract contains forbidden '${forbidden_pattern}'")
  endif()
endforeach()

message(STATUS
  "Verified per-eye SSLR prepass contract: b0, b12, t0-t2, s0-s2, MRT0-MRT1")

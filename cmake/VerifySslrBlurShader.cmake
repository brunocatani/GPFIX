if(NOT DEFINED FXC_EXECUTABLE OR
    NOT DEFINED SHADER_BINARY OR
    NOT DEFINED SHADER_SOURCE)
  message(FATAL_ERROR
    "VerifySslrBlurShader requires FXC_EXECUTABLE, SHADER_BINARY, and SHADER_SOURCE")
endif()
foreach(required_file IN ITEMS
    "${FXC_EXECUTABLE}" "${SHADER_BINARY}" "${SHADER_SOURCE}")
  if(NOT EXISTS "${required_file}")
    message(FATAL_ERROR
      "SSLR blur shader verification input is missing: ${required_file}")
  endif()
endforeach()

file(READ "${SHADER_SOURCE}" shader_source)
foreach(required_text IN ITEMS
    "centerX >= 0.5f"
    "0.5f + halfTexel"
    "0.5f - halfTexel"
    "-3.294215f"
    "-1.407333f"
    "1.407333f"
    "3.294215f")
  string(FIND "${shader_source}" "${required_text}" found_at)
  if(found_at EQUAL -1)
    message(FATAL_ERROR
      "SSLR stereo-boundary source regression: '${required_text}' is absent")
  endif()
endforeach()

file(SIZE "${SHADER_BINARY}" shader_size)
file(SHA256 "${SHADER_BINARY}" shader_sha256)
if(NOT shader_size EQUAL 1532 OR
    NOT shader_sha256 STREQUAL
      "cd5a5f6c4f2faf238403ca8bc366a00557f39f373c22b6cdbbc67588c5e0e25d")
  message(FATAL_ERROR
    "Generated SSLR blur shader identity changed: size=${shader_size}, sha256=${shader_sha256}")
endif()

execute_process(
  COMMAND "${FXC_EXECUTABLE}" /dumpbin /nologo "${SHADER_BINARY}"
  RESULT_VARIABLE dump_result
  OUTPUT_VARIABLE shader_assembly
  ERROR_VARIABLE dump_error)
if(NOT dump_result EQUAL 0)
  message(FATAL_ERROR
    "FXC could not disassemble the generated SSLR blur shader: ${dump_error}")
endif()

foreach(required_pattern IN ITEMS
    "vs_5_0"
    "dcl_constantbuffer CB0\\[1\\]"
    "dcl_input v0.xyz"
    "dcl_input v1.xy"
    "dcl_output_siv o0.xyzw, position"
    "dcl_output o1.xy"
    "dcl_output o2.xy"
    "dcl_output o3.xy"
    "dcl_output o4.xy"
    "dcl_output o5.xy")
  if(NOT shader_assembly MATCHES "${required_pattern}")
    message(FATAL_ERROR
      "Generated SSLR blur shader contract is missing '${required_pattern}'")
  endif()
endforeach()
foreach(forbidden_pattern IN ITEMS
    "dcl_sampler"
    "dcl_resource"
    "dcl_uav"
    "dcl_constantbuffer CB[1-9]")
  if(shader_assembly MATCHES "${forbidden_pattern}")
    message(FATAL_ERROR
      "Generated SSLR blur shader contract contains forbidden '${forbidden_pattern}'")
  endif()
endforeach()

message(STATUS
  "Verified eye-isolated SSLR horizontal blur vertex contract: b0, POSITION, five UV taps")

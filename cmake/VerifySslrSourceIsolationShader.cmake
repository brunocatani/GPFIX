if(NOT DEFINED FXC_EXECUTABLE OR
    NOT DEFINED SHADER_BINARY OR
    NOT DEFINED SHADER_SOURCE)
  message(FATAL_ERROR
    "VerifySslrSourceIsolationShader requires FXC_EXECUTABLE, SHADER_BINARY, and SHADER_SOURCE")
endif()
foreach(required_file IN ITEMS
    "${FXC_EXECUTABLE}" "${SHADER_BINARY}" "${SHADER_SOURCE}")
  if(NOT EXISTS "${required_file}")
    message(FATAL_ERROR
      "SSLR source-isolation verification input is missing: ${required_file}")
  endif()
endforeach()

file(READ "${SHADER_SOURCE}" shader_source)
foreach(required_text IN ITEMS
    "Diagnostic-only SSLR raytrace replacement"
    "return 0.0f")
  string(FIND "${shader_source}" "${required_text}" found_at)
  if(found_at EQUAL -1)
    message(FATAL_ERROR
      "SSLR source-isolation source regression: '${required_text}' is absent")
  endif()
endforeach()

file(SIZE "${SHADER_BINARY}" shader_size)
file(SHA256 "${SHADER_BINARY}" shader_sha256)
if(NOT shader_size EQUAL 452 OR
    NOT shader_sha256 STREQUAL
      "a50322503078f81912c21a5ca660b573a481aae9a2f21f3d22173414654a06bc")
  message(FATAL_ERROR
    "Generated SSLR source-isolation identity changed: size=${shader_size}, sha256=${shader_sha256}")
endif()

execute_process(
  COMMAND "${FXC_EXECUTABLE}" /dumpbin /nologo "${SHADER_BINARY}"
  RESULT_VARIABLE dump_result
  OUTPUT_VARIABLE shader_assembly
  ERROR_VARIABLE dump_error)
if(NOT dump_result EQUAL 0)
  message(FATAL_ERROR
    "FXC could not disassemble the SSLR source-isolation shader: ${dump_error}")
endif()

foreach(required_pattern IN ITEMS
    "ps_5_0"
    "dcl_output o0.xyzw"
    "mov o0.xyzw, l\\(0,0,0,0\\)"
    "ret")
  if(NOT shader_assembly MATCHES "${required_pattern}")
    message(FATAL_ERROR
      "SSLR source-isolation contract is missing '${required_pattern}'")
  endif()
endforeach()
foreach(forbidden_pattern IN ITEMS
    "dcl_constantbuffer"
    "dcl_sampler"
    "dcl_resource"
    "dcl_uav"
    "dcl_input")
  if(shader_assembly MATCHES "${forbidden_pattern}")
    message(FATAL_ERROR
      "SSLR source-isolation contract contains forbidden '${forbidden_pattern}'")
  endif()
endforeach()

message(STATUS
  "Verified diagnostic SSLR zero-output contract: no inputs/resources, RGBA=0")

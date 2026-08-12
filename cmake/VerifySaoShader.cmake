if(NOT DEFINED FXC_EXECUTABLE OR
    NOT DEFINED SHADER_BINARY OR
    NOT DEFINED SHADER_SOURCE)
  message(FATAL_ERROR
    "VerifySaoShader requires FXC_EXECUTABLE, SHADER_BINARY, and SHADER_SOURCE")
endif()
foreach(required_file IN ITEMS
    "${FXC_EXECUTABLE}" "${SHADER_BINARY}" "${SHADER_SOURCE}")
  if(NOT EXISTS "${required_file}")
    message(FATAL_ERROR "SAO shader verification input is missing: ${required_file}")
  endif()
endforeach()

file(READ "${SHADER_SOURCE}" shader_source)
foreach(required_text IN ITEMS
    "kTileOutputWidth = 960"
    "kFilterRadius = 6"
    "width >> 1u"
    "sampleX = eyeBoundary - 1"
    "sampleX = eyeBoundary")
  string(FIND "${shader_source}" "${required_text}" found_at)
  if(found_at EQUAL -1)
    message(FATAL_ERROR
      "SAO stereo-boundary source regression: '${required_text}' is absent")
  endif()
endforeach()

file(SIZE "${SHADER_BINARY}" shader_size)
file(SHA256 "${SHADER_BINARY}" shader_sha256)
if(NOT shader_size EQUAL 3564 OR
    NOT shader_sha256 STREQUAL
      "d390578f8f6cea606fed706fcc041c421c5d724e48536544fda83d702feaada9")
  message(FATAL_ERROR
    "Generated SAO shader identity changed: size=${shader_size}, sha256=${shader_sha256}")
endif()

execute_process(
  COMMAND "${FXC_EXECUTABLE}" /dumpbin /nologo "${SHADER_BINARY}"
  RESULT_VARIABLE dump_result
  OUTPUT_VARIABLE shader_assembly
  ERROR_VARIABLE dump_error)
if(NOT dump_result EQUAL 0)
  message(FATAL_ERROR
    "FXC could not disassemble the generated SAO shader: ${dump_error}")
endif()

foreach(required_pattern IN ITEMS
    "cs_5_0"
    "dcl_constantbuffer CB0\\[1\\]"
    "dcl_resource_texture2d.* t0"
    "dcl_uav_typed_texture2d.* u0"
    "dcl_tgsm_structured g0, 8, 972"
    "dcl_thread_group 972, 1, 1")
  if(NOT shader_assembly MATCHES "${required_pattern}")
    message(FATAL_ERROR
      "Generated SAO shader contract is missing '${required_pattern}'")
  endif()
endforeach()
foreach(forbidden_pattern IN ITEMS
    "dcl_sampler"
    "dcl_resource_[^\n]* t[1-9]"
    "dcl_uav_[^\n]* u[1-9]"
    "dcl_constantbuffer CB[1-9]")
  if(shader_assembly MATCHES "${forbidden_pattern}")
    message(FATAL_ERROR
      "Generated SAO shader contract contains forbidden '${forbidden_pattern}'")
  endif()
endforeach()

message(STATUS
  "Verified seam-aware SAO shader identity and contract: b0, t0, u0, 972x1x1")

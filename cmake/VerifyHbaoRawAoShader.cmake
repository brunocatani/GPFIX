if(NOT DEFINED FXC_EXECUTABLE OR
    NOT DEFINED SHADER_BINARY OR
    NOT DEFINED SHADER_SOURCE)
  message(FATAL_ERROR
    "VerifyHbaoRawAoShader requires FXC_EXECUTABLE, SHADER_BINARY, and SHADER_SOURCE")
endif()
foreach(required_file IN ITEMS
    "${FXC_EXECUTABLE}" "${SHADER_BINARY}" "${SHADER_SOURCE}")
  if(NOT EXISTS "${required_file}")
    message(FATAL_ERROR
      "HBAO shader verification input is missing: ${required_file}")
  endif()
endforeach()

file(READ "${SHADER_SOURCE}" shader_source)
foreach(required_text IN ITEMS
    "static const int DirectionCount = 8"
    "static const int StepCount = 4"
    "static const float HbaoIntensityScale = 0.25f"
    "maximumHorizonSin"
    "attenuatedHorizonSin"
    "const float tangentAngle = asin"
    "const float horizonAngle = asin"
    "sin(horizonAngle) - sin(tangentAngle)"
    "clampInternalEyeSampleX"
    "projectionPixelX"
    "motionDirection.x * 0.5f"
    "motion.x * 0.5f"
    "clampInternalEyeUv"
    "depthAgreement * motionAgreement * 0.99f")
  string(FIND "${shader_source}" "${required_text}" found_at)
  if(found_at EQUAL -1)
    message(FATAL_ERROR
      "HBAO source regression: '${required_text}' is absent")
  endif()
endforeach()

file(SIZE "${SHADER_BINARY}" shader_size)
file(SHA256 "${SHADER_BINARY}" shader_sha256)
if(NOT shader_size EQUAL 42284 OR
    NOT shader_sha256 STREQUAL
      "8b317ce0c3b442646002827e26c25b8e82a84973c6a788c5d3d59dd7e81e673a")
  message(FATAL_ERROR
    "Generated HBAO shader identity changed: size=${shader_size}, sha256=${shader_sha256}")
endif()

execute_process(
  COMMAND "${FXC_EXECUTABLE}" /dumpbin /nologo "${SHADER_BINARY}"
  RESULT_VARIABLE dump_result
  OUTPUT_VARIABLE shader_assembly
  ERROR_VARIABLE dump_error)
if(NOT dump_result EQUAL 0)
  message(FATAL_ERROR
    "FXC could not disassemble the generated HBAO shader: ${dump_error}")
endif()

foreach(required_pattern IN ITEMS
    "cs_5_0"
    "dcl_constantbuffer CB0\\[4\\]"
    "dcl_sampler s0"
    "dcl_sampler s2"
    "dcl_sampler s3"
    "dcl_resource_texture2d.* t0"
    "dcl_resource_texture2d.* t1"
    "dcl_resource_texture2d.* t2"
    "dcl_resource_texture2d.* t3"
    "dcl_uav_typed_texture2d.* u0"
    "dcl_thread_group 16, 16, 1")
  if(NOT shader_assembly MATCHES "${required_pattern}")
    message(FATAL_ERROR
      "Generated HBAO shader contract is missing '${required_pattern}'")
  endif()
endforeach()
foreach(forbidden_pattern IN ITEMS
    "dcl_sampler s1"
    "dcl_sampler s[4-9]"
    "dcl_resource_[^\n]* t[4-9]"
    "dcl_uav_[^\n]* u[1-9]"
    "dcl_constantbuffer CB[1-9]")
  if(shader_assembly MATCHES "${forbidden_pattern}")
    message(FATAL_ERROR
      "Generated HBAO shader contract contains forbidden '${forbidden_pattern}'")
  endif()
endforeach()

message(STATUS
  "Verified stereo HBAO contract: 8 azimuths x 4 steps, b0, s0/s2/s3, t0-t3, u0, 16x16")

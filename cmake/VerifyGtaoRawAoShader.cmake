if(NOT DEFINED FXC_EXECUTABLE OR
    NOT DEFINED SHADER_BINARY OR
    NOT DEFINED SHADER_SOURCE OR
    NOT DEFINED NOTICE_FILE)
  message(FATAL_ERROR
    "VerifyGtaoRawAoShader requires FXC_EXECUTABLE, SHADER_BINARY, SHADER_SOURCE, and NOTICE_FILE")
endif()
foreach(required_file IN ITEMS
    "${FXC_EXECUTABLE}" "${SHADER_BINARY}" "${SHADER_SOURCE}"
    "${NOTICE_FILE}")
  if(NOT EXISTS "${required_file}")
    message(FATAL_ERROR
      "GTAO verification input is missing: ${required_file}")
  endif()
endforeach()

file(READ "${SHADER_SOURCE}" shader_source)
file(READ "${NOTICE_FILE}" notice_source)
foreach(required_text IN ITEMS
    "adapted from Intel XeGTAO/GTAO under MIT"
    "static const uint SliceCount = 3u"
    "static const uint StepCount = 6u"
    "static const uint VisibilitySectorCount = 32u"
    "static const float GtaoThicknessFraction = 0.125f"
    "static const float GtaoCenterDepthScale = 0.99920f"
    "const float gtaoCenterDepth = centerDepth * GtaoCenterDepthScale"
    "static const float GtaoGrazingFadeStart = 0.10f"
    "static const float GtaoGrazingFadeEnd = 0.50f"
    "eyeLocalPixelX"
    "isInsideSourceEye"
    "spatiotemporalNoise"
    "projectedNormalAngle"
    "sampleFraction *= sampleFraction"
    "sampleDelta - viewVector * thickness"
    "const float viewFacing = saturate(dot(normal, viewVector))"
    "return lerp(1.0f, gtaoAccessibility, grazingReliability)"
    "visibilityIntervalMask"
    "visibilityMask |= visibilityIntervalMask"
    "countbits(visibilityMask)"
    "GtaoPower"
    "motionDirection.x * 0.5f"
    "motion.x * 0.5f"
    "depthAgreement * motionAgreement * 0.99f")
  string(FIND "${shader_source}" "${required_text}" found_at)
  if(found_at EQUAL -1)
    message(FATAL_ERROR
      "GTAO source regression: '${required_text}' is absent")
  endif()
endforeach()
foreach(required_notice IN ITEMS
    "Intel Corporation"
    "Michal Drobot"
    "MIT License")
  string(FIND "${notice_source}" "${required_notice}" found_at)
  if(found_at EQUAL -1)
    message(FATAL_ERROR
      "GTAO third-party notice regression: '${required_notice}' is absent")
  endif()
endforeach()

file(SIZE "${SHADER_BINARY}" shader_size)
file(SHA256 "${SHADER_BINARY}" shader_sha256)
if(NOT shader_size EQUAL 13440 OR
    NOT shader_sha256 STREQUAL
      "4341289c6647b3552104d498128f710a2da3854725aa195102eb969f3e53e630")
  message(FATAL_ERROR
    "Generated GTAO shader identity changed: size=${shader_size}, sha256=${shader_sha256}")
endif()

execute_process(
  COMMAND "${FXC_EXECUTABLE}" /dumpbin /nologo "${SHADER_BINARY}"
  RESULT_VARIABLE dump_result
  OUTPUT_VARIABLE shader_assembly
  ERROR_VARIABLE dump_error)
if(NOT dump_result EQUAL 0)
  message(FATAL_ERROR
    "FXC could not disassemble the generated GTAO shader: ${dump_error}")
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
      "Generated GTAO shader contract is missing '${required_pattern}'")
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
      "Generated GTAO shader contract contains forbidden '${forbidden_pattern}'")
  endif()
endforeach()

message(STATUS
  "Verified AO-only stereo GTAO: 3 slices x 2 sides x 6 steps, 32-bit visibility union, stock host contract")

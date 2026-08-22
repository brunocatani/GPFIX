if(NOT DEFINED FXC_EXECUTABLE OR
    NOT DEFINED SHADER_BINARY OR
    NOT DEFINED SHADER_SOURCE OR
    NOT DEFINED REPROJECTION_SOURCE OR
    NOT DEFINED PROBE_SOURCE)
  message(FATAL_ERROR
    "VerifySaoRawAoShader requires FXC_EXECUTABLE, SHADER_BINARY, and SHADER_SOURCE")
endif()
foreach(required_file IN ITEMS
    "${FXC_EXECUTABLE}" "${SHADER_BINARY}" "${SHADER_SOURCE}"
    "${REPROJECTION_SOURCE}" "${PROBE_SOURCE}")
  if(NOT EXISTS "${required_file}")
    message(FATAL_ERROR
      "Raw SAO shader verification input is missing: ${required_file}")
  endif()
endforeach()

file(READ "${SHADER_SOURCE}" shader_source)
file(READ "${REPROJECTION_SOURCE}" reprojection_source)
file(READ "${PROBE_SOURCE}" probe_source)
foreach(required_text IN ITEMS
    "eyeLocalX * 2 + 1"
    "clampInternalEyeSampleX"
    "eyeLocalUvX"
    "CurrentToPreviousView[3]"
    "PreviousViewTranslationAndAvailability"
    "reprojectStaticReceiver"
    "predictedHistoryDepth"
    "expectedPackedMotion"
    "cameraHistoryValid"
    "sampleIndex < 5"
    "const float radius = SsaoInfo.y"
    "motionDirection.x * 0.5f"
    "motion.x * 0.5f"
    "clampInternalEyeUv"
    "depthAgreement * motionAgreement * 0.99f")
  string(FIND "${shader_source}" "${required_text}" found_at)
  if(found_at EQUAL -1)
    message(FATAL_ERROR
      "Raw SAO stereo source regression: '${required_text}' is absent")
  endif()
endforeach()

foreach(required_text IN ITEMS
    "kSaoSetupRva = 0x028863D0"
    "kSaoFramePhaseOffset = 0x110"
    "kCameraWorldRotationOffset = 0x70"
    "kCameraWorldTranslationOffset = 0xA0"
    "currentToPrevious"
    "translationAndAvailability"
    "captureFrame"
    "makeReprojectionConstants"
    "UpdateSubresource"
    "CSGetConstantBuffers"
    "CSSetConstantBuffers"
    "installSaoTemporalReprojectionCapture()"
    "MH_CreateHook"
    "MH_QueueEnableHook"
    "MH_ApplyQueued")
  string(FIND "${reprojection_source}" "${required_text}" found_at)
  if(found_at EQUAL -1)
    message(FATAL_ERROR
      "SAO temporal reprojection regression: '${required_text}' is absent")
  endif()
endforeach()
foreach(required_text IN ITEMS
    "ShaderSemantic::saoRawAo"
    "activeSaoRawAoCompute"
    "installSaoTemporalReprojectionCapture()"
    "ScopedSaoTemporalReprojection")
  string(FIND "${probe_source}" "${required_text}" found_at)
  if(found_at EQUAL -1)
    message(FATAL_ERROR
      "SAO temporal dispatch regression: '${required_text}' is absent")
  endif()
endforeach()

file(SIZE "${SHADER_BINARY}" shader_size)
file(SHA256 "${SHADER_BINARY}" shader_sha256)
if(NOT shader_size EQUAL 8820 OR
    NOT shader_sha256 STREQUAL
      "2a430588361cab5df18b864c0ccc58db196f2e76ea42d6fbbd826005eeafc367")
  message(FATAL_ERROR
    "Generated raw SAO shader identity changed: size=${shader_size}, sha256=${shader_sha256}")
endif()

execute_process(
  COMMAND "${FXC_EXECUTABLE}" /dumpbin /nologo "${SHADER_BINARY}"
  RESULT_VARIABLE dump_result
  OUTPUT_VARIABLE shader_assembly
  ERROR_VARIABLE dump_error)
if(NOT dump_result EQUAL 0)
  message(FATAL_ERROR
    "FXC could not disassemble the generated raw SAO shader: ${dump_error}")
endif()

foreach(required_pattern IN ITEMS
    "cs_5_0"
    "dcl_constantbuffer CB0\\[4\\]"
    "dcl_constantbuffer CB1\\[4\\]"
    "dcl_sampler s0"
    "dcl_sampler s2"
    "dcl_sampler s3"
    "dcl_resource_texture2d.* t0"
    "dcl_resource_texture2d.* t1"
    "dcl_resource_texture2d.* t2"
    "dcl_resource_texture2d.* t3"
    "dcl_uav_typed_texture2d.* u0"
    "dcl_thread_group 16, 16, 1"
    "0\\.027500, 0\\.055000")
  if(NOT shader_assembly MATCHES "${required_pattern}")
    message(FATAL_ERROR
      "Generated raw SAO shader contract is missing '${required_pattern}'")
  endif()
endforeach()
foreach(forbidden_pattern IN ITEMS
    "dcl_sampler s1"
    "dcl_sampler s[4-9]"
    "dcl_resource_[^\n]* t[4-9]"
    "dcl_uav_[^\n]* u[1-9]"
    "dcl_constantbuffer CB[2-9]")
  if(shader_assembly MATCHES "${forbidden_pattern}")
    message(FATAL_ERROR
      "Generated raw SAO shader contract contains forbidden '${forbidden_pattern}'")
  endif()
endforeach()

message(STATUS
  "Verified world-reprojected stereo SAO history: b0/b1, s0/s2/s3, t0-t3, u0, 16x16")

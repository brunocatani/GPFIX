if(NOT DEFINED FXC_EXECUTABLE OR
    NOT DEFINED SHADER_BINARY OR
    NOT DEFINED SHADER_SOURCE)
  message(FATAL_ERROR
    "VerifySslrViewSpaceRaytraceShader requires FXC_EXECUTABLE, SHADER_BINARY, and SHADER_SOURCE")
endif()
foreach(required_file IN ITEMS
    "${FXC_EXECUTABLE}" "${SHADER_BINARY}" "${SHADER_SOURCE}")
  if(NOT EXISTS "${required_file}")
    message(FATAL_ERROR
      "SSLR view-space raytrace input is missing: ${required_file}")
  endif()
endforeach()

file(READ "${SHADER_SOURCE}" shader_source)
foreach(required_text IN ITEMS
    "CameraData[61]"
    "WorldHistoryParameters : register(b11)"
    "DepthTexture : register(t0)"
    "DirectionTexture : register(t1)"
    "ViewDepthTexture : register(t2)"
    "SceneColorTexture : register(t3)"
    "WorldRadianceTexture : register(t4)"
    "WorldValidityTexture : register(t5)"
    "WorldGeometryTexture : register(t6)"
    "PreviousReflectionTexture : register(t7)"
    "PreviousReceiverTexture : register(t8)"
    "PreviousCameraParameters : register(b13)"
    "SceneColorSampler : register(s3)"
    "WorldRadianceSampler : register(s4)"
    "WorldGeometrySampler : register(s5)"
    "geometryHistoryConfidence"
    "receiverWorld"
    "loadSurfaceReflectionHistory"
    "PreviousCameraData[59u + eye].xyz"
    "positionError"
    "CameraData[59u].xyz + CameraData[60u].xyz"
    "WorldCurrentHitFullDistance"
    "WorldCurrentHitZeroDistance"
    "WorldCurrentHitMinimumConfidence"
    "distanceOwnership"
    "confidenceOwnership"
    "currentOwnership"
    "decodeDirection"
    "reflectedWorld = decodeDirection"
    "reflected = normalize(transformRows("
    "loadWorldRadiance("
    "reflectedWorld,"
    "loadPrepassData"
    "DirectionTexture.Load"
    "ViewDepthTexture.Load"
    "loadWorldRadiance"
    "worldValidity"
    "WorldSourceBlendReserved > 0.5f"
    "return float4(worldRadiance, worldValidity)"
    "worldValidity > 0.05f"
    "loadViewDepth"
    "reconstructLinearPosition"
    "viewDepth / eyeRay.z"
    "projectPosition"
    "viewDepthGap"
    "rightEye = input.uv.x >= 0.5f"
    "maximumSteps = 32u"
    "refinementSteps = 5u"
    "maximumTravel = 1000.0f"
    "return rightEye ? uv.x > 0.5f : uv.x < 0.5f")
  string(FIND "${shader_source}" "${required_text}" found_at)
  if(found_at EQUAL -1)
    message(FATAL_ERROR
      "SSLR view-space source regression: '${required_text}' is absent")
  endif()
endforeach()

file(SIZE "${SHADER_BINARY}" shader_size)
file(SHA256 "${SHADER_BINARY}" shader_sha256)
if(NOT shader_size EQUAL 19000 OR
    NOT shader_sha256 STREQUAL
      "7c00228f5b9e849dfe9f30fd606900f6127fa95b8b435526a30396ddfa08c423")
  message(FATAL_ERROR
    "Generated SSLR view-space shader identity changed: size=${shader_size}, sha256=${shader_sha256}")
endif()

execute_process(
  COMMAND "${FXC_EXECUTABLE}" /dumpbin /nologo "${SHADER_BINARY}"
  RESULT_VARIABLE dump_result
  OUTPUT_VARIABLE shader_assembly
  ERROR_VARIABLE dump_error)
if(NOT dump_result EQUAL 0)
  message(FATAL_ERROR
    "FXC could not disassemble the view-space SSLR shader: ${dump_error}")
endif()

foreach(required_pattern IN ITEMS
    "ps_5_0"
    "dcl_constantbuffer CB11\\[4\\]"
    "dcl_constantbuffer CB12\\[61\\], dynamicIndexed"
    "dcl_constantbuffer CB13\\[61\\], dynamicIndexed"
    "dcl_sampler s3"
    "dcl_sampler s4"
    "dcl_sampler s5"
    "dcl_resource_texture2d.* t0"
    "dcl_resource_texture2d.* t1"
    "dcl_resource_texture2d.* t2"
    "dcl_resource_texture2d.* t3"
    "dcl_resource_texturecube.* t4"
    "dcl_resource_texturecube.* t5"
    "dcl_resource_texturecube.* t6"
    "dcl_resource_texture2d.* t7"
    "dcl_resource_texture2d.* t8"
    "dcl_input_ps_siv linear noperspective v0.xy, position"
    "dcl_input_ps linear v1.xy"
    "dcl_output o0.xyzw"
    "loop"
    "l\\(32\\)"
    "l\\(998.000000\\)")
  if(NOT shader_assembly MATCHES "${required_pattern}")
    message(FATAL_ERROR
      "Generated SSLR view-space contract is missing '${required_pattern}'")
  endif()
endforeach()
foreach(forbidden_pattern IN ITEMS
    "dcl_sampler s[0-2]"
    "dcl_sampler s[6-9]"
    "dcl_resource_[^\n]* t9"
    "dcl_uav")
  if(shader_assembly MATCHES "${forbidden_pattern}")
    message(FATAL_ERROR
      "Generated SSLR view-space contract contains forbidden '${forbidden_pattern}'")
  endif()
endforeach()

message(STATUS
  "Verified per-eye SSLR plus world and surface history: b11-b13, t0-t8, s3-s5, exact prepass loads, 32 steps")

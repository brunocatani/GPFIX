if(NOT DEFINED FXC_EXECUTABLE OR
   NOT DEFINED SAMPLE_BINARY OR NOT DEFINED DIRECTION_BINARY OR
   NOT DEFINED PRESENT_BINARY OR NOT DEFINED BLEND_BINARY OR
   NOT DEFINED SHADER_SOURCE OR NOT DEFINED TRANSFORMER_SOURCE OR
   NOT DEFINED FIX_SOURCE OR NOT DEFINED PROBE_SOURCE)
  message(FATAL_ERROR
    "VerifyWaterStereoReflection requires FXC, template, transformer, fix, and probe inputs")
endif()
foreach(required_file IN ITEMS
    "${FXC_EXECUTABLE}" "${SAMPLE_BINARY}" "${DIRECTION_BINARY}"
    "${PRESENT_BINARY}" "${BLEND_BINARY}"
    "${SHADER_SOURCE}" "${TRANSFORMER_SOURCE}" "${FIX_SOURCE}"
    "${PROBE_SOURCE}")
  if(NOT EXISTS "${required_file}")
    message(FATAL_ERROR
      "Water stereo reflection input is missing: ${required_file}")
  endif()
endforeach()

file(READ "${SHADER_SOURCE}" shader)
file(READ "${TRANSFORMER_SOURCE}" transformer)
file(READ "${FIX_SOURCE}" fix)
file(READ "${PROBE_SOURCE}" probe)
foreach(required_text IN ITEMS
    "CameraData[61]"
    "WaterSceneColor : register(t1)"
    "WaterSceneDepth : register(t7)"
    "WaterSceneSampler : register(s1)"
    "input.eyeIndex != 0u"
    "incidentViewFromScreen"
    "reflectedWaterView"
    "receiverViewFromScreen"
    "length(input.eyeRelativeReceiver)"
    "stableWaterNormalView"
    "cross(ddx(receiver), ddy(receiver))"
    "tangent * detail.x"
    "eyeOriginFromMidpoint"
    "viewToMidpointWorld"
    "projectMidpointWorld"
    "sharedDepthGap"
    "VisualizeWaterReflectionDirectionPS"
    "PresentWaterDiagnosticPS"
    "input.diagnostic.rgb * scale"
    "0.02f + hue * 0.16f"
    "input.receiverView"
    "input.waterNormal"
    "maximumSteps = 32u"
    "refinementSteps = 5u"
    "reconstructScenePosition"
    "projectPosition"
    "WaterSceneColor.SampleLevel"
    "input.nativeReflection.a")
  string(FIND "${shader}" "${required_text}" found_at)
  if(found_at EQUAL -1)
    message(FATAL_ERROR
      "Water stereo reflection source regression: '${required_text}' is absent")
  endif()
endforeach()
foreach(required_text IN ITEMS
    "kWaterOriginalSize = 8228"
    "kSampleInsertionWord = 942"
    "kReflectionBlendInsertionWord = 1120"
    "kExpectedOriginalTemporaryCount = 11"
    "kCorrectedReflectionTemporary = 11"
    "kScratchTemporary = 12"
    "std::pair<std::uint32_t, std::uint32_t>{ 12U, 61U }"
    "RegisterSource{ kOperandInput, 5U }"
    "RegisterSource{ kOperandInput, 6U }"
    "RegisterSource{ kOperandInput, 1U }"
    "sample.temporaryCount"
    "presentationBody"
    "finalInsertionWord"
    "preserveOutput"
    "blend.temporaryCount")
  string(FIND "${transformer}" "${required_text}" found_at)
  if(found_at EQUAL -1)
    message(FATAL_ERROR
      "Water shader transformer regression: '${required_text}' is absent")
  endif()
endforeach()
foreach(required_text IN ITEMS
    "isStockWaterReflectionPixel"
    "transformWaterReflectionShader"
    "gpfix_water_reflection_sample_ps"
    "gpfix_water_reflection_direction_ps"
    "gpfix_water_reflection_present_ps"
    "gpfix_water_reflection_blend_ps")
  string(FIND "${fix}" "${required_text}" found_at)
  if(found_at EQUAL -1)
    message(FATAL_ERROR
      "Water reflection selection regression: '${required_text}' is absent")
  endif()
endforeach()
foreach(required_text IN ITEMS
    "selectWaterReflectionPixelShader"
    "waterReflectionVariants.publish"
    "waterReflectionVariants.select"
    "waterReflectionStereoFixEnabled()"
    "waterReflectionRayDiagnosticEnabled()"
    "waterReflectionStockFallbacks")
  string(FIND "${probe}" "${required_text}" found_at)
  if(found_at EQUAL -1)
    message(FATAL_ERROR
      "Water reflection hook regression: '${required_text}' is absent")
  endif()
endforeach()

execute_process(
  COMMAND "${FXC_EXECUTABLE}" /dumpbin /nologo "${PRESENT_BINARY}"
  RESULT_VARIABLE present_result
  OUTPUT_VARIABLE present_assembly
  ERROR_VARIABLE present_error)
if(NOT present_result EQUAL 0)
  message(FATAL_ERROR
    "FXC could not disassemble final water diagnostic presentation: ${present_error}")
endif()
foreach(pattern IN ITEMS
    "ps_5_0"
    "dcl_input_ps linear v0.xyzw"
    "dcl_output o0.xyzw"
    "mov o0.w, l\\(1\\.000000\\)")
  if(NOT present_assembly MATCHES "${pattern}")
    message(FATAL_ERROR
      "Water diagnostic presentation is missing '${pattern}'")
  endif()
endforeach()

execute_process(
  COMMAND "${FXC_EXECUTABLE}" /dumpbin /nologo "${DIRECTION_BINARY}"
  RESULT_VARIABLE direction_result
  OUTPUT_VARIABLE direction_assembly
  ERROR_VARIABLE direction_error)
if(NOT direction_result EQUAL 0)
  message(FATAL_ERROR
    "FXC could not disassemble water direction diagnostic: ${direction_error}")
endif()
foreach(pattern IN ITEMS
    "ps_5_0"
    "dcl_constantbuffer CB12\\[40\\], dynamicIndexed"
    "dcl_input_ps linear v0.xyz"
    "dcl_input_ps linear v2.xy"
    "dcl_input_ps constant v3.x")
  if(NOT direction_assembly MATCHES "${pattern}")
    message(FATAL_ERROR
      "Water direction diagnostic is missing '${pattern}'")
  endif()
endforeach()

execute_process(
  COMMAND "${FXC_EXECUTABLE}" /dumpbin /nologo "${SAMPLE_BINARY}"
  RESULT_VARIABLE sample_result
  OUTPUT_VARIABLE sample_assembly
  ERROR_VARIABLE sample_error)
if(NOT sample_result EQUAL 0)
  message(FATAL_ERROR
    "FXC could not disassemble water raytrace template: ${sample_error}")
endif()
foreach(pattern IN ITEMS
    "ps_5_0"
    "dcl_constantbuffer CB12\\[61\\], dynamicIndexed"
    "dcl_sampler s1"
    "dcl_resource_texture2d.* t1"
    "dcl_resource_texture2d.* t7"
    "dcl_input_ps linear v0.xyz"
    "dcl_input_ps linear v1.xyz"
    "dcl_input_ps linear v2.xy"
    "dcl_input_ps constant v3.x"
    "dcl_input_ps linear v4.xyz"
    "loop"
    "l\\(32\\)")
  if(NOT sample_assembly MATCHES "${pattern}")
    message(FATAL_ERROR
      "Water raytrace template is missing '${pattern}'")
  endif()
endforeach()

execute_process(
  COMMAND "${FXC_EXECUTABLE}" /dumpbin /nologo "${BLEND_BINARY}"
  RESULT_VARIABLE blend_result
  OUTPUT_VARIABLE blend_assembly
  ERROR_VARIABLE blend_error)
if(NOT blend_result EQUAL 0)
  message(FATAL_ERROR
    "FXC could not disassemble water blend template: ${blend_error}")
endif()
foreach(pattern IN ITEMS
    "dcl_input_ps linear v0.xyzw"
    "dcl_input_ps linear v1.xyzw"
    "mov_sat"
    "mov o0.w, v0.w")
  if(NOT blend_assembly MATCHES "${pattern}")
    message(FATAL_ERROR
      "Water blend template is missing '${pattern}'")
  endif()
endforeach()

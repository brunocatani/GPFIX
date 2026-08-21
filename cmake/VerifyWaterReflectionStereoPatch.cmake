function(gpfix_verify_water_reflection_stereo_patch
    fix_header patch_source probe_source controller_source)
  foreach(source_path IN ITEMS
      "${fix_header}" "${patch_source}" "${probe_source}"
      "${controller_source}")
    if(NOT EXISTS "${source_path}")
      message(FATAL_ERROR
        "Water reflection stereo source is missing: ${source_path}")
    endif()
  endforeach()
  file(READ "${fix_header}" fix)
  file(READ "${patch_source}" patch)
  file(READ "${probe_source}" probe)
  file(READ "${controller_source}" controller)
  foreach(required_text IN ITEMS
      "stockHash = 0xEA529A783C995AAEull"
      "stockSize = 8228"
      "0xE6317B53u"
      "0x00B124E8u"
      "0x04F357A5u"
      "0xF27F3D61u")
    string(FIND "${fix}" "${required_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Water reflection identity regression: '${required_text}' is absent")
    endif()
  endforeach()
  foreach(required_text IN ITEMS
      "kStockReflectionSamples"
      "kStereoLocalUv"
      "kStereoReflectionSamples"
      "recomputeDxbcChecksum(candidate)"
      "words[1] = static_cast<std::uint32_t>(words.size())")
    string(FIND "${patch}" "${required_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Water reflection patch regression: '${required_text}' is absent")
    endif()
  endforeach()
  foreach(required_text IN ITEMS
      "fixes::selectWaterReflectionPixelShader"
      "waterReflectionVariants.publish"
      "waterReflectionVariants.select"
      "runtime::waterReflectionStereoFixEnabled()"
      "waterReflectionStockFallbacks")
    string(FIND "${probe}" "${required_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Water reflection hook regression: '${required_text}' is absent")
    endif()
  endforeach()
  foreach(required_text IN ITEMS
      "std::atomic_bool waterReflectionStereoFix{ true }"
      "policy.waterReflectionStereoFix"
      "waterReflectionStereoFixEnabled()")
    string(FIND "${controller}" "${required_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Water reflection control regression: '${required_text}' is absent")
    endif()
  endforeach()
endfunction()

if(DEFINED WATER_REFLECTION_FIX_HEADER AND
   DEFINED WATER_REFLECTION_STEREO_PATCH_SOURCE AND
   DEFINED PROBE_SOURCE AND DEFINED VISUAL_CONTROLLER_SOURCE)
  gpfix_verify_water_reflection_stereo_patch(
    "${WATER_REFLECTION_FIX_HEADER}"
    "${WATER_REFLECTION_STEREO_PATCH_SOURCE}"
    "${PROBE_SOURCE}"
    "${VISUAL_CONTROLLER_SOURCE}")
endif()

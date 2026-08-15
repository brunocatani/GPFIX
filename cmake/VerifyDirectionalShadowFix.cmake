function(gpfix_verify_directional_shadow_fix
    header_path source_path probe_path)
  foreach(required_path IN ITEMS
      "${header_path}" "${source_path}" "${probe_path}")
    if(NOT EXISTS "${required_path}")
      message(FATAL_ERROR
        "Directional-shadow regression input is missing: ${required_path}")
    endif()
  endforeach()

  file(READ "${header_path}" fix_header)
  foreach(required_text IN ITEMS
      "activeFinalCascadeCutoffDiagnostic"
      "DirectionalShadowBytecodeSelection"
      "selectDirectionalShadowPixelShader")
    string(FIND "${fix_header}" "${required_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Directional-shadow interface regression: '${required_text}' is absent")
    endif()
  endforeach()

  file(READ "${source_path}" fix_source)
  foreach(required_text IN ITEMS
      "active"
      "9,388-byte"
      "kStockFinalCascadeCutoff"
      "kFinalCascadeCutoffBypassed"
      "0x0010002A"
      "0x00004001"
      "0x3F800000"
      "findUniqueSequence"
      "recomputeDxbcChecksum"
      "diagnostics::isStockDirectionalShadowPixel"
      "patchedBytecode.swap(candidate)")
    string(FIND "${fix_source}" "${required_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Directional-shadow patch regression: '${required_text}' is absent")
    endif()
  endforeach()

  file(READ "${probe_path}" probe_source)
  foreach(required_text IN ITEMS
      "selectDirectionalShadowPixelShader"
      "directionalShadowReplacementAttempts"
      "directionalShadowReplacementAccepted"
      "directionalShadowStockFallbacks")
    string(FIND "${probe_source}" "${required_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Directional-shadow probe regression: '${required_text}' is absent")
    endif()
  endforeach()
endfunction()

if(DEFINED DIRECTIONAL_SHADOW_FIX_HEADER AND
    DEFINED DIRECTIONAL_SHADOW_FIX_SOURCE AND
    DEFINED PROBE_SOURCE)
  gpfix_verify_directional_shadow_fix(
    "${DIRECTIONAL_SHADOW_FIX_HEADER}"
    "${DIRECTIONAL_SHADOW_FIX_SOURCE}"
    "${PROBE_SOURCE}")
endif()

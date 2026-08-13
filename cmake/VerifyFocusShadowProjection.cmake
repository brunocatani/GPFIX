function(gpfix_verify_focus_shadow_projection
    fix_header patch_source probe_source)
  foreach(source_path IN ITEMS
      "${fix_header}" "${patch_source}" "${probe_source}")
    if(NOT EXISTS "${source_path}")
      message(FATAL_ERROR
        "Focus-shadow projection source is missing: ${source_path}")
    endif()
  endforeach()

  file(READ "${fix_header}" fix_text)
  foreach(required_text IN ITEMS
      "19504"
      "0xF4EBA56324D74051ull"
      "0x6C19C7D4u"
      "0xFF8FE5A6u"
      "0x94E7B9E2u"
      "0xC02418F2u"
      "isStockFocusShadowPixel")
    string(FIND "${fix_text}" "${required_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Focus-shadow identity regression: '${required_text}' is absent")
    endif()
  endforeach()

  file(READ "${patch_source}" patch_text)
  foreach(required_text IN ITEMS
      "kStockEyeIndexedProjection"
      "0x08000026u"
      "0x0F000023u"
      "kEyeStrideLiteralIndices"
      "sharedCameraStride"
      "recomputeDxbcChecksum")
    string(FIND "${patch_text}" "${required_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Focus-shadow patch regression: '${required_text}' is absent")
    endif()
  endforeach()

  file(READ "${probe_source}" probe_text)
  foreach(required_text IN ITEMS
      "fixes::selectFocusShadowPixelShader"
      "focusShadowReplacementAttempts"
      "focusShadowReplacementAccepted"
      "focusShadowStockFallbacks"
      "Focus-shadow replacement completed")
    string(FIND "${probe_text}" "${required_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Focus-shadow render-boundary regression: '${required_text}' is absent")
    endif()
  endforeach()
endfunction()

if(DEFINED FOCUS_SHADOW_FIX_HEADER AND
    DEFINED FOCUS_SHADOW_PATCH_SOURCE AND
    DEFINED PROBE_SOURCE)
  gpfix_verify_focus_shadow_projection(
    "${FOCUS_SHADOW_FIX_HEADER}"
    "${FOCUS_SHADOW_PATCH_SOURCE}"
    "${PROBE_SOURCE}")
endif()

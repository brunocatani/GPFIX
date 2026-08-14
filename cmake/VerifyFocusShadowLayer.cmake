function(gpfix_verify_focus_shadow_layer
    fix_header patch_source probe_source)
  foreach(source_path IN ITEMS
      "${fix_header}" "${patch_source}" "${probe_source}")
    if(NOT EXISTS "${source_path}")
      message(FATAL_ERROR
        "Focus-shadow layer source is missing: ${source_path}")
    endif()
  endforeach()

  file(READ "${fix_header}" fix_text)
  foreach(required_text IN ITEMS
      "FocusShadowLayerReplacement"
      "arrayLayerOne"
      "selectFocusShadowLayerPixelShader")
    string(FIND "${fix_text}" "${required_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Focus-shadow layer selection regression: '${required_text}' is absent")
    endif()
  endforeach()

  file(READ "${patch_source}" patch_text)
  foreach(required_text IN ITEMS
      "kStockLayerOperand"
      "0x0020801Au"
      "0x00000002u"
      "0x0000000Bu"
      "kLayerOneOperand"
      "0x0020800Au"
      "0x00000008u"
      "kExpectedLayerOperandCount = 3"
      "recomputeDxbcChecksum")
    string(FIND "${patch_text}" "${required_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Focus-shadow layer patch regression: '${required_text}' is absent")
    endif()
  endforeach()

  file(READ "${probe_source}" probe_text)
  foreach(required_text IN ITEMS
      "fixes::selectFocusShadowLayerPixelShader"
      "focusShadowLayerReplacementAttempts"
      "focusShadowLayerReplacementAccepted"
      "focusShadowLayerStockFallbacks")
    string(FIND "${probe_text}" "${required_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Focus-shadow layer render-boundary regression: '${required_text}' is absent")
    endif()
  endforeach()
endfunction()

if(DEFINED FOCUS_SHADOW_LAYER_FIX_HEADER AND
    DEFINED FOCUS_SHADOW_LAYER_PATCH_SOURCE AND
    DEFINED PROBE_SOURCE)
  gpfix_verify_focus_shadow_layer(
    "${FOCUS_SHADOW_LAYER_FIX_HEADER}"
    "${FOCUS_SHADOW_LAYER_PATCH_SOURCE}"
    "${PROBE_SOURCE}")
endif()

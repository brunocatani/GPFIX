function(gpfix_verify_focus_shadow_capture
    capture_header capture_source probe_source)
  foreach(source_path IN ITEMS
      "${capture_header}" "${capture_source}" "${probe_source}")
    if(NOT EXISTS "${source_path}")
      message(FATAL_ERROR
        "Focus-shadow capture source is missing: ${source_path}")
    endif()
  endforeach()

  file(READ "${capture_header}" header_text)
  foreach(required_text IN ITEMS
      "19504"
      "0xF4EBA56324D74051ull"
      "0x6C19C7D4u"
      "0xFF8FE5A6u"
      "0x94E7B9E2u"
      "0xC02418F2u"
      "isStockFocusShadowPixel"
      "kFocusShadowDFLightRegisterCount = 46"
      "kFocusShadowCameraRegisterCount = 48")
    string(FIND "${header_text}" "${required_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Focus-shadow capture identity regression: '${required_text}' is absent")
    endif()
  endforeach()

  file(READ "${capture_source}" capture_text)
  foreach(required_text IN ITEMS
      "D3D11_DEVICE_CONTEXT_IMMEDIATE"
      "D3D11_USAGE_STAGING"
      "D3D11_CPU_ACCESS_READ"
      "D3D11_MAP_FLAG_DO_NOT_WAIT"
      "description.ByteWidth >= requiredBytes"
      "PSGetConstantBuffers"
      "CopyResource"
      "CapturePhase::copyIssued"
      "CapturePhase::complete")
    string(FIND "${capture_text}" "${required_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Focus-shadow asynchronous capture regression: '${required_text}' is absent")
    endif()
  endforeach()

  file(READ "${probe_source}" probe_text)
  foreach(required_text IN ITEMS
      "diagnostics::isStockFocusShadowPixel(record->identity)"
      "diagnostics::advanceFocusShadowCapture(context)"
      "diagnostics::focusShadowCaptureSnapshot()"
      "Focus-shadow GPU packet"
      "regular eye0 b12[32..35]"
      "regular eye1 b12[36..39]"
      "alternate eye0 b12[40..43]"
      "alternate eye1 b12[44..47]")
    string(FIND "${probe_text}" "${required_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Focus-shadow render-boundary regression: '${required_text}' is absent")
    endif()
  endforeach()

  foreach(forbidden_text IN ITEMS
      "selectFocusShadowPixelShader"
      "patchStockFocusShadowSharedLightProjection"
      "focusShadowReplacementAttempts")
    string(FIND "${probe_text}" "${forbidden_text}" found_at)
    if(NOT found_at EQUAL -1)
      message(FATAL_ERROR
        "Disproved focus-shadow replacement remains in the render path: '${forbidden_text}'")
    endif()
  endforeach()
endfunction()

if(DEFINED FOCUS_SHADOW_CAPTURE_HEADER AND
    DEFINED FOCUS_SHADOW_CAPTURE_SOURCE AND
    DEFINED PROBE_SOURCE)
  gpfix_verify_focus_shadow_capture(
    "${FOCUS_SHADOW_CAPTURE_HEADER}"
    "${FOCUS_SHADOW_CAPTURE_SOURCE}"
    "${PROBE_SOURCE}")
endif()

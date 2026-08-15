function(gpfix_verify_directional_shadow_capture
    header_path source_path probe_path)
  foreach(required_path IN ITEMS
      "${header_path}" "${source_path}" "${probe_path}")
    if(NOT EXISTS "${required_path}")
      message(FATAL_ERROR
        "Directional-shadow capture input is missing: ${required_path}")
    endif()
  endforeach()

  file(READ "${header_path}" capture_header)
  foreach(required_text IN ITEMS
      "0x2BF99E4AE72E5F31"
      "9388"
      "0xEE23B97E"
      "kDirectionalShadowDFLightRegisterCount = 46"
      "kDirectionalShadowStereoRegisterCount = 1"
      "kDirectionalShadowCameraRegisterCount = 85"
      "kDirectionalShadowCaptureFrameCount = 48"
      "isStockDirectionalShadowPixel"
      "directionalShadowCaptureNeedsDraw"
      "advanceDirectionalShadowCapture"
      "directionalShadowCaptureSnapshot")
    string(FIND "${capture_header}" "${required_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Directional-shadow capture contract lost '${required_text}'")
    endif()
  endforeach()

  file(READ "${source_path}" capture_source)
  foreach(required_text IN ITEMS
      "kDFLightConstantBufferSlot = 2"
      "kStereoConstantBufferSlot = 8"
      "kCameraConstantBufferSlot = 12"
      "kSceneDepthResourceSlot = 3"
      "kShadowMapResourceSlot = 5"
      "kInitialCaptureDelay"
      "kCaptureInterval"
      "D3D11_USAGE_STAGING"
      "D3D11_CPU_ACCESS_READ"
      "D3D11_MAP_FLAG_DO_NOT_WAIT"
      "PSGetConstantBuffers"
      "PSGetShaderResources"
      "RSGetViewports"
      "CopyResource"
      "capturePhase.store"
      "captureWriter.test_and_set"
      "targetExecutions.fetch_add"
      "capturedFrameCount.store")
    string(FIND "${capture_source}" "${required_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Directional-shadow asynchronous capture lost '${required_text}'")
    endif()
  endforeach()
  foreach(forbidden_text IN ITEMS
      "std::ofstream"
      "CreateFile"
      "Sleep("
      "D3D11_MAP_FLAG_NONE"
      "while ("
      "for (;;)")
    string(FIND "${capture_source}" "${forbidden_text}" found_at)
    if(NOT found_at EQUAL -1)
      message(FATAL_ERROR
        "Directional-shadow render callback contains forbidden '${forbidden_text}'")
    endif()
  endforeach()

  file(READ "${probe_path}" probe_source)
  foreach(required_text IN ITEMS
      "diagnostics::isStockDirectionalShadowPixel(record->identity)"
      "diagnostics::directionalShadowCaptureNeedsDraw()"
      "diagnostics::advanceDirectionalShadowCapture(context)"
      "diagnostics::directionalShadowCaptureSnapshot()"
      "target=active-dflight-9388"
      "targetExecutions"
      "Directional-shadow sun-relative capture"
      "Directional-shadow frame")
    string(FIND "${probe_source}" "${required_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Directional-shadow probe integration lost '${required_text}'")
    endif()
  endforeach()
  foreach(forbidden_text IN ITEMS
      "selectDirectionalShadowPixelShader"
      "directionalShadowReplacementAttempts"
      "directionalShadowReplacementAccepted"
      "directionalShadowStockFallbacks")
    string(FIND "${probe_source}" "${forbidden_text}" found_at)
    if(NOT found_at EQUAL -1)
      message(FATAL_ERROR
        "Disproved directional-shadow patch path remains: '${forbidden_text}'")
    endif()
  endforeach()
endfunction()

if(DEFINED DIRECTIONAL_SHADOW_CAPTURE_HEADER AND
    DEFINED DIRECTIONAL_SHADOW_CAPTURE_SOURCE AND
    DEFINED PROBE_SOURCE)
  gpfix_verify_directional_shadow_capture(
    "${DIRECTIONAL_SHADOW_CAPTURE_HEADER}"
    "${DIRECTIONAL_SHADOW_CAPTURE_SOURCE}"
    "${PROBE_SOURCE}")
endif()

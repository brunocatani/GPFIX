function(gpfix_verify_probe_contract source_path)
  if(NOT EXISTS "${source_path}")
    message(FATAL_ERROR "D3D11 probe source is missing: ${source_path}")
  endif()
  file(READ "${source_path}" probe_source)
  foreach(required_text IN ITEMS
      "findMainModuleImport"
      "D3D11CreateDeviceAndSwapChain"
      "*import != exported"
      "kCreateVertexShaderVtableIndex = 12"
      "kVSSetShaderVtableIndex = 11"
      "addressBelongsToModule"
      "captureMinHookPatchIdentity"
      "fixes::selectSaoComputeShader"
      "fixes::selectHbaoComputeShader"
      "fixes::executeStandaloneGtao"
      "fixes::observeGtaoCameraBinding"
      "fixes::observeGtaoMap"
      "fixes::observeGtaoUnmap"
      "fixes::selectSslrVertexShader"
      "fixes::selectSslrPixelShader"
      "saoRawAoStockFallbacks"
      "saoBlurStockFallbacks"
      "sslrBlurVertexStockFallbacks"
      "sslrPrepassStockFallbacks"
      "sslrRaytraceStockFallbacks"
      "classifySslrBindingStack"
      "RtlCaptureStackBackTrace"
      "0x027DE930"
      "0x027DF780"
      "kOMSetRenderTargetsVtableIndex = 33"
      "kOMSetRenderTargetsAndUnorderedAccessViewsVtableIndex = 34"
      "std::array<MethodDetour, 15>"
      "kMapVtableIndex = 14"
      "kUnmapVtableIndex = 15"
      "hookMap"
      "hookUnmap"
      "hookVSSetShader"
      "sslrVertexVariants.select"
      "sslrPixelVariants.select"
      "reflectionCompositeVariants.select"
      "saoComputeVariants.select"
      "runtime::saoMode()"
      "config::SaoMode::vanilla"
      "config::SaoMode::corrected"
      "config::SaoMode::hbao"
      "SaoVariant::hbao"
      "config::SaoMode::gtao"
      "activeStandaloneGtao"
      "runtime::sslrFullFixEnabled()"
      "runtime::cubemapStereoFixEnabled()"
      "runtime::reflectionWorldMode()"
      "CompositeVariant::rawSslr"
      "CompositeVariant::rawCubemap"
      "CompositeVariant::rawStockCubemap"
      "runtime::focusShadowResourceFixEnabled()"
      "hookOMSetRenderTargets"
      "hookOMSetRenderTargetsAndUnorderedAccessViews"
      "diagnostics::observeFocusShadowRenderTargets("
      "diagnostics::observeFocusShadowDepthDraw()"
      "activeSslrRaytracePixel"
      "ScopedSslrWorldRadianceDraw"
      "initializeSslrWorldRadiance(device, context)"
      "Reflection hot A/B follows GPFIX.ini"
      "recordPixelExecution"
      "recordComputeExecution")
    string(FIND "${probe_source}" "${required_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "D3D11 probe contract regression: '${required_text}' is absent")
    endif()
  endforeach()
  foreach(forbidden_text IN ITEMS
      "REL::Relocation"
      "REL::ID"
      "CreateTexture2D("
      "CopyResource("
      "UpdateSubresource("
      "cameraBufferCaptureState"
      "reportCameraBufferCapture")
    string(FIND "${probe_source}" "${forbidden_text}" found_at)
    if(NOT found_at EQUAL -1)
      message(FATAL_ERROR
        "D3D11 boundary must not mutate resources; forbidden '${forbidden_text}' found")
    endif()
  endforeach()
endfunction()

if(DEFINED PROBE_SOURCE)
  gpfix_verify_probe_contract("${PROBE_SOURCE}")
endif()

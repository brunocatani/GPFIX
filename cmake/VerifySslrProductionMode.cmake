function(gpfix_verify_sslr_production_mode source_path)
  if(NOT EXISTS "${source_path}")
    message(FATAL_ERROR
      "SSLR production-mode input is missing: ${source_path}")
  endif()

  file(READ "${source_path}" implementation_source)
  foreach(required_text IN ITEMS
      "gpfix_sslr_raytrace_ps"
      "SslrRaytraceRuntimeMode::viewSpaceRay"
      "patchStockSslrRaytracePixel(stockBytes, patchStorage)"
      "SslrShaderReplacement::raytracePixel")
    string(FIND "${implementation_source}" "${required_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "SSLR production-mode regression: '${required_text}' is absent")
    endif()
  endforeach()

  foreach(forbidden_text IN ITEMS
      "SourceIsolation"
      "source_isolation"
      "kSslrSourceIsolationDiagnostic")
    string(FIND "${implementation_source}" "${forbidden_text}" found_at)
    if(NOT found_at EQUAL -1)
      message(FATAL_ERROR
        "SSLR production-mode regression: diagnostic '${forbidden_text}' remains")
    endif()
  endforeach()
endfunction()

if(DEFINED SSLR_FIX_SOURCE)
  gpfix_verify_sslr_production_mode("${SSLR_FIX_SOURCE}")
endif()

function(gpfix_verify_sslr_source_isolation_mode header_path source_path)
  foreach(required_file IN ITEMS "${header_path}" "${source_path}")
    if(NOT EXISTS "${required_file}")
      message(FATAL_ERROR
        "SSLR source-isolation mode input is missing: ${required_file}")
    endif()
  endforeach()

  file(READ "${header_path}" header_source)
  file(READ "${source_path}" implementation_source)
  foreach(required_text IN ITEMS
      "kSslrSourceIsolationDiagnostic = true"
      "gpfix_sslr_source_isolation_ps"
      "if constexpr (kSslrSourceIsolationDiagnostic)")
    string(FIND
      "${header_source}\n${implementation_source}"
      "${required_text}"
      found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "SSLR source-isolation mode regression: '${required_text}' is absent")
    endif()
  endforeach()
endfunction()

if(DEFINED SSLR_FIX_HEADER AND DEFINED SSLR_FIX_SOURCE)
  gpfix_verify_sslr_source_isolation_mode(
    "${SSLR_FIX_HEADER}" "${SSLR_FIX_SOURCE}")
endif()

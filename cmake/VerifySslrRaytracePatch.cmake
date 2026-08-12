function(gpfix_verify_sslr_raytrace_patch source_path)
  if(NOT EXISTS "${source_path}")
    message(FATAL_ERROR "SSLR raytrace patch source is missing: ${source_path}")
  endif()
  file(READ "${source_path}" patch_source)
  foreach(required_text IN ITEMS
      "kStockFade"
      "kStereoFade"
      "kStockFinalBounds"
      "kStereoEyeGuard"
      "localCenteredX = (abs(packedX - 0.5) - 0.25) * 4"
      "localCenteredY = (packedY - 0.5) * 2"
      "findUniqueSequence"
      "recomputeDxbcChecksum"
      "patchedBytecode.swap(candidate)")
    string(FIND "${patch_source}" "${required_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "SSLR raytrace patch regression: '${required_text}' is absent")
    endif()
  endforeach()
endfunction()

if(DEFINED SSLR_RAYTRACE_PATCH_SOURCE)
  gpfix_verify_sslr_raytrace_patch("${SSLR_RAYTRACE_PATCH_SOURCE}")
endif()

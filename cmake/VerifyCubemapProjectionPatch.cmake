function(gpfix_verify_cubemap_projection_patch header_path source_path)
  foreach(required_file IN ITEMS "${header_path}" "${source_path}")
    if(NOT EXISTS "${required_file}")
      message(FATAL_ERROR
        "Cubemap projection patch input is missing: ${required_file}")
    endif()
  endforeach()
  file(READ "${header_path}" header_source)
  file(READ "${source_path}" patch_source)
  foreach(required_text IN ITEMS
      "identity.bytecodeSize == 9564"
      "identity.hash == 0x0903D20AD75EBB0Eull"
      "0xBA70684Du"
      "kStockEyeMatrixSelector"
      "kSharedEyeMatrixSelector"
      "0x07000029u"
      "0x07000001u"
      "recomputeDxbcChecksum"
      "patchedBytecode.clear()")
    string(FIND
      "${header_source}\n${patch_source}"
      "${required_text}"
      found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Cubemap projection patch regression: '${required_text}' is absent")
    endif()
  endforeach()
endfunction()

if(DEFINED CUBEMAP_FIX_HEADER AND DEFINED CUBEMAP_PATCH_SOURCE)
  gpfix_verify_cubemap_projection_patch(
    "${CUBEMAP_FIX_HEADER}" "${CUBEMAP_PATCH_SOURCE}")
endif()

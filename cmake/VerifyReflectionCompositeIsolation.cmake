function(gpfix_verify_reflection_composite_isolation header_path source_path)
  foreach(required_file IN ITEMS "${header_path}" "${source_path}")
    if(NOT EXISTS "${required_file}")
      message(FATAL_ERROR
        "Reflection-composite isolation input is missing: ${required_file}")
    endif()
  endforeach()

  file(READ "${header_path}" header_source)
  file(READ "${source_path}" patch_source)
  foreach(required_text IN ITEMS
      "kStockReflectionCompositeIdentities"
      "9348"
      "0x59FAED17411F08C7ull"
      "0xAFC6ED93u"
      "9564"
      "0x0903D20AD75EBB0Eull"
      "0xBA70684Du"
      "11100"
      "0x81247323F5EF60D3ull"
      "0x919483EBu"
      "11316"
      "0x29D9E8483ACB1988ull"
      "0x7BDA24FCu"
      "kStockCubemapSample"
      "kStockRegularCameraDeclaration"
      "kCyclopeanRegularCameraDeclaration"
      "kConditionalCameraDeclaration"
      "kStockEyeMatrixOffset"
      "kPackedEyeMatrixOffset"
      "kStockEyeLocalIndex"
      "kPackedEyeLocalIndex"
      "kStockRegularPositionReconstruction"
      "kRegularCyclopeanOriginCorrection"
      "kStockConditionalPositionReconstruction"
      "kConditionalCyclopeanOriginCorrection"
      "kStockRegularReflectionDot"
      "kRegularConstantIncident"
      "kStockConditionalReflectionDot"
      "kConditionalConstantIncident"
      "kStockSslrAlphaBlend"
      "kStockFinalCompositeOutput"
      "kRawCubemapFinalOutput"
      "kConditionalCubemapSample"
      "kConditionalSslrSample"
      "kConditionalCubemapStage"
      "kStockConditionalFinalOutput"
      "kConditionalRawCubemapFinalOutput"
      "0x00000041u"
      "0x8D000048u"
      "0x0700001Du"
      "0x07000001u"
      "0x07000055u"
      "0x0000003Bu"
      "0x0000003Cu"
      "0x00909006u"
      "0xBF800000u"
      "0x05000036u"
      "0x00102072u"
      "patchStockReflectionCompositeConstantIncidentCubemap"
      "recomputeDxbcChecksum(candidate)"
      "patchedBytecode.clear()")
    string(FIND
      "${header_source}\n${patch_source}"
      "${required_text}"
      found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Reflection-composite isolation regression: '${required_text}' is absent")
    endif()
  endforeach()
endfunction()

if(DEFINED REFLECTION_COMPOSITE_FIX_HEADER AND
   DEFINED REFLECTION_COMPOSITE_PATCH_SOURCE)
  gpfix_verify_reflection_composite_isolation(
    "${REFLECTION_COMPOSITE_FIX_HEADER}"
    "${REFLECTION_COMPOSITE_PATCH_SOURCE}")
endif()

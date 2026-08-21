function(gpfix_verify_water_reflection_capture
    capture_header capture_source probe_source)
  foreach(source_path IN ITEMS
      "${capture_header}" "${capture_source}" "${probe_source}")
    if(NOT EXISTS "${source_path}")
      message(FATAL_ERROR
        "Water reflection capture source is missing: ${source_path}")
    endif()
  endforeach()
  file(READ "${capture_header}" header)
  file(READ "${capture_source}" capture)
  file(READ "${probe_source}" probe)
  foreach(required_text IN ITEMS
      "stockHash = 0xEA529A783C995AAEull"
      "stockSize = 8228"
      "0xE6317B53u"
      "0x00B124E8u"
      "0x04F357A5u"
      "0xF27F3D61u")
    string(FIND "${header}" "${required_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Water consumer identity regression: '${required_text}' is absent")
    endif()
  endforeach()
  foreach(required_text IN ITEMS
      "kReflectionSlots{ 9, 10 }"
      "kExpectedWidth = 2688"
      "kExpectedHeight = 1440"
      "DXGI_FORMAT_R8G8B8A8_UNORM_SRGB"
      "D3D11_BIND_RENDER_TARGET"
      "D3D11_BIND_SHADER_RESOURCE"
      "producerClaimed.compare_exchange_strong"
      "ShaderSemantic::waterReflectionProducer")
    string(FIND "${capture}" "${required_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Water producer trace regression: '${required_text}' is absent")
    endif()
  endforeach()
  foreach(forbidden_text IN ITEMS
      "CreateTexture2D(" "CopyResource(" "Map(" "UpdateSubresource(")
    string(FIND "${capture}" "${forbidden_text}" found_at)
    if(NOT found_at EQUAL -1)
      message(FATAL_ERROR
        "Water producer trace must remain read-only; found '${forbidden_text}'")
    endif()
  endforeach()
  foreach(required_text IN ITEMS
      "observeWaterReflectionActivity(context)"
      "observeWaterReflectionRenderTargets("
      "waterReflectionProducerTargetActive()"
      "WaterReflectionProducer")
    string(FIND "${probe}" "${required_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Water producer probe integration regression: '${required_text}' is absent")
    endif()
  endforeach()
endfunction()

if(DEFINED WATER_REFLECTION_CAPTURE_HEADER AND
   DEFINED WATER_REFLECTION_CAPTURE_SOURCE AND DEFINED PROBE_SOURCE)
  gpfix_verify_water_reflection_capture(
    "${WATER_REFLECTION_CAPTURE_HEADER}"
    "${WATER_REFLECTION_CAPTURE_SOURCE}"
    "${PROBE_SOURCE}")
endif()

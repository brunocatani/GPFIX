function(gpfix_verify_focus_shadow_resource_fix
    fix_header fix_source capture_source probe_source)
  foreach(source_path IN ITEMS
      "${fix_header}" "${fix_source}" "${capture_source}" "${probe_source}")
    if(NOT EXISTS "${source_path}")
      message(FATAL_ERROR
        "Focus-shadow resource correction source is missing: ${source_path}")
    endif()
  endforeach()

  file(READ "${fix_header}" header_text)
  foreach(required_text IN ITEMS
      "ScopedFocusShadowMapBinding"
      "observeExactFocusShadowMapTarget"
      "focusShadowResourceFixSnapshot"
      "bindingsRestored")
    string(FIND "${header_text}" "${required_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Focus-shadow resource interface regression: '${required_text}' is absent")
    endif()
  endforeach()

  file(READ "${fix_source}" fix_text)
  foreach(required_text IN ITEMS
      "kFocusShadowResourceSlot = 5"
      "kFocusShadowMapWidth = 8192"
      "kFocusShadowMapHeight = 8192"
      "kFocusShadowMapArraySize = 4"
      "DXGI_FORMAT_D16_UNORM"
      "DXGI_FORMAT_R16_TYPELESS"
      "DXGI_FORMAT_R16_UNORM"
      "D3D11_DSV_DIMENSION_TEXTURE2DARRAY"
      "D3D11_SRV_DIMENSION_TEXTURE2DARRAY"
      "D3D11_BIND_DEPTH_STENCIL"
      "D3D11_BIND_SHADER_RESOURCE"
      "CreateShaderResourceView"
      "PSGetShaderResources"
      "PSSetShaderResources"
      "ScopedFocusShadowMapBinding::~ScopedFocusShadowMapBinding"
      "bindingsApplied.fetch_add"
      "bindingsRestored.fetch_add")
    string(FIND "${fix_text}" "${required_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Focus-shadow resource correction regression: '${required_text}' is absent")
    endif()
  endforeach()

  file(READ "${capture_source}" capture_text)
  string(FIND "${capture_text}"
    "fixes::observeExactFocusShadowMapTarget(depthTarget)" observed_at)
  if(observed_at EQUAL -1)
    message(FATAL_ERROR
      "Exact focus map publication no longer feeds the resource correction")
  endif()

  file(READ "${probe_source}" probe_text)
  foreach(required_text IN ITEMS
      "fixes::ScopedFocusShadowMapBinding"
      "activeStockFocusShadowPixel()"
      "diagnostics::isStockFocusShadowPixel("
      "fixes::focusShadowResourceFixSnapshot()"
      "Focus-shadow resource correction")
    string(FIND "${probe_text}" "${required_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Exact focus draw binding regression: '${required_text}' is absent")
    endif()
  endforeach()
endfunction()

if(DEFINED FOCUS_SHADOW_RESOURCE_FIX_HEADER AND
    DEFINED FOCUS_SHADOW_RESOURCE_FIX_SOURCE AND
    DEFINED FOCUS_SHADOW_CAPTURE_SOURCE AND
    DEFINED PROBE_SOURCE)
  gpfix_verify_focus_shadow_resource_fix(
    "${FOCUS_SHADOW_RESOURCE_FIX_HEADER}"
    "${FOCUS_SHADOW_RESOURCE_FIX_SOURCE}"
    "${FOCUS_SHADOW_CAPTURE_SOURCE}"
    "${PROBE_SOURCE}")
endif()

function(gpfix_verify_visual_feature_contract controller_source loader_source)
  if(NOT EXISTS "${controller_source}")
    message(FATAL_ERROR
      "Visual feature controller source is missing: ${controller_source}")
  endif()
  if(NOT EXISTS "${loader_source}")
    message(FATAL_ERROR "Loader source is missing: ${loader_source}")
  endif()
  file(READ "${controller_source}" controller)
  file(READ "${loader_source}" loader)
  foreach(required_text IN ITEMS
      "0x03740E38"
      "0x037C69F8"
      "0x037C6A10"
      "0x037C76E8"
      "0x03924D50"
      "0x03924D68"
      "0x03924EB8"
      "0x03924ED0"
      "0x039255F0"
      "0x03925608"
      "kRendererConfigRva = 0x068787F0"
      "kImageSpaceManagerPointerRva = 0x068789E8"
      "kSunbeamsAvailabilityRva = 0x0689AC94"
      "kSaoEffectVtableRva = 0x030B8FD8"
      "saoEffectIndex = 0x47"
      "validateRipTarget"
      "writableRange"
      "InterlockedExchange8"
      "FOLDERID_Documents"
      "L\"My Games\" / L\"Fallout4VR\" / L\"GPFIX.ini\""
      "preserveStartupCapability"
      "reloadIfChanged(false)"
      "std::atomic_bool saoStereoFix{ true }"
      "std::atomic_bool saoHbao{}"
      "std::atomic_bool saoGtao{}"
      "std::atomic_bool sslrFullFix{ true }"
      "std::atomic_bool sslrWorldRadiance{ true }"
      "std::atomic_bool cubemapStereoFix{ true }"
      "std::atomic<ReflectionWorldMode> reflectionWorldModeValue"
      "std::atomic_bool focusShadowResourceFix{ true }"
      "std::atomic_bool waterReflectionRayDiagnostic{}"
      "policy.sslrFullFix"
      "policy.saoStereoFix"
      "policy.saoHbao"
      "policy.saoGtao"
      "policy.sslrWorldRadiance"
      "policy.cubemapStereoFix"
      "policy.rawReflectionWorld"
      "policy.rawCubemapWorld"
      "policy.focusShadowResourceFix"
      "policy.waterReflectionRayDiagnostic"
      "sslrFullFixEnabled()"
      "saoStereoFixEnabled()"
      "saoHbaoEnabled()"
      "saoGtaoEnabled()"
      "sslrWorldRadianceEnabled()"
      "cubemapStereoFixEnabled()"
      "reflectionWorldMode()"
      "focusShadowResourceFixEnabled()"
      "waterReflectionRayDiagnosticEnabled()")
    string(FIND "${controller}" "${required_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Visual feature contract regression: '${required_text}' is absent")
    endif()
  endforeach()
  foreach(forbidden_text IN ITEMS
      "REL::Relocation"
      "REL::ID"
      "Data/F4SE/Plugins"
      "mods/"
      "profiles/")
    string(FIND "${controller}" "${forbidden_text}" found_at)
    if(NOT found_at EQUAL -1)
      message(FATAL_ERROR
        "Visual feature contract contains forbidden '${forbidden_text}'")
    endif()
  endforeach()
  foreach(loader_text IN ITEMS
      "F4SE::Init(a_f4se, false)"
      "startVisualFeatureController()"
      "installEarlyD3D11Probe()")
    string(FIND "${loader}" "${loader_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Visual feature startup contract regression: '${loader_text}' is absent")
    endif()
  endforeach()
  string(FIND "${loader}" "F4SE::Init(a_f4se, false)" init_at)
  string(FIND "${loader}" "startVisualFeatureController()" controller_at)
  string(FIND "${loader}" "installEarlyD3D11Probe()" probe_at)
  if(NOT init_at LESS controller_at OR NOT controller_at LESS probe_at)
    message(FATAL_ERROR
      "Visual feature controller must start after F4SE initialization and before renderer interception")
  endif()
endfunction()

if(DEFINED VISUAL_CONTROLLER_SOURCE AND DEFINED LOADER_SOURCE)
  gpfix_verify_visual_feature_contract(
    "${VISUAL_CONTROLLER_SOURCE}"
    "${LOADER_SOURCE}")
endif()

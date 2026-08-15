function(gpfix_verify_world_frustum_fix fix_header fix_source controller_source probe_source)
  foreach(required_file IN ITEMS
      "${fix_header}"
      "${fix_source}"
      "${controller_source}"
      "${probe_source}")
    if(NOT EXISTS "${required_file}")
      message(FATAL_ERROR
        "World frustum contract source is missing: ${required_file}")
    endif()
  endforeach()

  file(READ "${fix_header}" header)
  file(READ "${fix_source}" source)
  file(READ "${controller_source}" controller)
  file(READ "${probe_source}" probe)

  foreach(required_text IN ITEMS
      "kWorldProjectionBuilderRva = 0x02804A90"
      "kMainWorldCameraPointerRva = 0x06885C80"
      "kMainCameraLoadRva = 0x028415E4"
      "kMainNearLoadRva = 0x028415EB"
      "kMainFarLoadRva = 0x028415F3"
      "kMainBuilderCallRva = 0x028415FE"
      "kMainNearValueRva = 0x06885CA8"
      "kMainFarValueRva = 0x06885CAC"
      "kExtendedFarPlane = 100'000.0F"
      "kWorldProjectionBuilderEntry"
      "camera != currentMainWorldCamera()"
      "runtime::extendedWorldFarPlaneEnabled()"
      "original(camera, verticalFovScale, selectedFar, nearPlane)"
      "captureCameraFrusta"
      "validateRelativeTarget"
      "MH_CreateHook"
      "MH_QueueEnableHook"
      "MH_ApplyQueued"
      "installWorldFrustumFix()")
    string(FIND "${source}" "${required_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "World frustum fix regression: '${required_text}' is absent")
    endif()
  endforeach()

  foreach(header_text IN ITEMS
      "WorldFrustumFixSnapshot"
      "installWorldFrustumFix()"
      "worldFrustumFixSnapshot()")
    string(FIND "${header}" "${header_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "World frustum public contract regression: '${header_text}' is absent")
    endif()
  endforeach()

  foreach(controller_text IN ITEMS
      "extendedWorldFarPlane"
      "extendedWorldFarPlaneEnabled()"
      "std::memory_order_release"
      "std::memory_order_acquire")
    string(FIND "${controller}" "${controller_text}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "World frustum hot-control regression: '${controller_text}' is absent")
    endif()
  endforeach()

  string(FIND "${probe}" "fixes::installWorldFrustumFix()" install_at)
  string(FIND "${probe}" "MH_ApplyQueued()" minhook_ready_at)
  if(install_at EQUAL -1 OR minhook_ready_at EQUAL -1 OR
      NOT minhook_ready_at LESS install_at)
    message(FATAL_ERROR
      "World frustum hook must install after GPFIX owns the initialized MinHook session")
  endif()

  foreach(forbidden_text IN ITEMS
      "REL::Relocation"
      "REL::ID"
      "MH_Initialize"
      "MH_Uninitialize")
    string(FIND "${source}" "${forbidden_text}" found_at)
    if(NOT found_at EQUAL -1)
      message(FATAL_ERROR
        "World frustum fix contains forbidden '${forbidden_text}'")
    endif()
  endforeach()
endfunction()

if(DEFINED WORLD_FRUSTUM_FIX_HEADER AND
   DEFINED WORLD_FRUSTUM_FIX_SOURCE AND
   DEFINED VISUAL_CONTROLLER_SOURCE AND
   DEFINED PROBE_SOURCE)
  gpfix_verify_world_frustum_fix(
    "${WORLD_FRUSTUM_FIX_HEADER}"
    "${WORLD_FRUSTUM_FIX_SOURCE}"
    "${VISUAL_CONTROLLER_SOURCE}"
    "${PROBE_SOURCE}")
endif()

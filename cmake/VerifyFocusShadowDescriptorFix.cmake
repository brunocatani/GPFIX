function(gpfix_verify_focus_shadow_descriptor_fix
    fix_header fix_source loader_source_path)
  foreach(required_file IN ITEMS
      "${fix_header}" "${fix_source}" "${loader_source_path}")
    if(NOT EXISTS "${required_file}")
      message(FATAL_ERROR
        "Focus-shadow descriptor verifier cannot read '${required_file}'")
    endif()
  endforeach()

  file(READ "${fix_header}" header_source)
  file(READ "${fix_source}" implementation_source)
  file(READ "${loader_source_path}" loader_source_text)

  foreach(required_header IN ITEMS
      "kFocusShadowPacketBypassBit = 0x100u"
      "descriptor & ~kFocusShadowPacketBypassBit"
      "installFocusShadowDescriptorFix() noexcept")
    string(FIND "${header_source}" "${required_header}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Focus-shadow descriptor header lost '${required_header}'")
    endif()
  endforeach()

  foreach(required_implementation IN ITEMS
      "kFocusShadowBypassInstructionRva ="
      "0x2847F12"
      "0x0F, 0xBA, 0xEB, 0x08"
      "0x0F, 0xBA, 0xF3, 0x08"
      "REL::Module::IsVR()"
      "F4SE::RUNTIME_VR_1_2_72"
      "VirtualProtect("
      "FlushInstructionCache("
      "kStockFocusShadowBypassInstruction.data()"
      "kCorrectedFocusShadowBypassInstruction.data()")
    string(FIND "${implementation_source}"
      "${required_implementation}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "Focus-shadow descriptor implementation lost '${required_implementation}'")
    endif()
  endforeach()

  foreach(required_loader IN ITEMS
      "#include \"fixes/FocusShadowDescriptorFix.h\""
      "installFocusShadowDescriptorFix()")
    string(FIND "${loader_source_text}" "${required_loader}" found_at)
    if(found_at EQUAL -1)
      message(FATAL_ERROR
        "GPFIX loader lost focus-shadow descriptor ownership '${required_loader}'")
    endif()
  endforeach()
endfunction()

if(DEFINED FOCUS_SHADOW_DESCRIPTOR_FIX_HEADER AND
   DEFINED FOCUS_SHADOW_DESCRIPTOR_FIX_SOURCE AND
   DEFINED LOADER_SOURCE)
  gpfix_verify_focus_shadow_descriptor_fix(
    "${FOCUS_SHADOW_DESCRIPTOR_FIX_HEADER}"
    "${FOCUS_SHADOW_DESCRIPTOR_FIX_SOURCE}"
    "${LOADER_SOURCE}")
endif()

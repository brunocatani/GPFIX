if(NOT DEFINED FXC_EXECUTABLE OR
    NOT DEFINED SHADER_BINARY OR
    NOT DEFINED SHADER_SOURCE)
  message(FATAL_ERROR
    "VerifySslrScreenHistoryGeometry requires FXC, binary, and source")
endif()
foreach(required_file IN ITEMS
    "${FXC_EXECUTABLE}" "${SHADER_BINARY}" "${SHADER_SOURCE}")
  if(NOT EXISTS "${required_file}")
    message(FATAL_ERROR
      "SSLR screen-history geometry input is missing: ${required_file}")
  endif()
endforeach()

file(READ "${SHADER_SOURCE}" shader_source)
foreach(required_text IN ITEMS
    "ReceiverViewDepth : register(t0)"
    "OutputReceiverWorld : register(u0)"
    "Fo4VrSceneConstants : register(b12)"
    "Scene[59u + eye].xyz"
    "transformRows(20u, receiverView)"
    "32u + eye * 4u"
    "numthreads(8, 8, 1)")
  string(FIND "${shader_source}" "${required_text}" found_at)
  if(found_at EQUAL -1)
    message(FATAL_ERROR
      "SSLR screen-history source regression: '${required_text}' is absent")
  endif()
endforeach()

file(SIZE "${SHADER_BINARY}" shader_size)
file(SHA256 "${SHADER_BINARY}" shader_sha256)
if(NOT shader_size EQUAL 2796 OR
    NOT shader_sha256 STREQUAL
      "d34b14c501dc319629a3b23c6d3b3caf1ae323d06d19fbc3dede3cb7d714067d")
  message(FATAL_ERROR
    "Generated SSLR screen-history identity changed: size=${shader_size}, sha256=${shader_sha256}")
endif()

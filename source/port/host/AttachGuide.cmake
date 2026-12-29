# Place guide-source and the exact SDK private-header slice under host/guide.
# Attach only after the generated title target and HUD are present.
include("${CMAKE_CURRENT_LIST_DIR}/guide/guide-source/CMakeLists.txt")
function(heavy_weapon_attach_guide target)
  rexglue_guide_attach(${target})
  target_include_directories(${target} PRIVATE "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/guide/private-headers/src")
  get_filename_component(_sdk_libdir "${rexglue_DIR}/../.." ABSOLUTE)
  find_library(_hw_sdl3 NAMES SDL3 PATHS "${_sdk_libdir}" NO_DEFAULT_PATH REQUIRED)
  target_link_libraries(${target} PRIVATE "${_hw_sdl3}")
endfunction()

function(heavy_weapon_attach_hud target)
  set(here "${CMAKE_CURRENT_FUNCTION_LIST_DIR}")
  set(font "${here}/fonts/selawik_semibold.ttf")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${font}")
  file(READ "${font}" bytes HEX)
  string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${bytes}")
  file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/heavy_weapon_hud_font.inc"
    CONTENT "static constexpr unsigned char kHeavyWeaponHudFont[]{@bytes@};\n" @ONLY)
  target_sources("${target}" PRIVATE "${here}/HeavyWeaponHud.cpp")
  target_include_directories("${target}" PRIVATE "${here}" "${here}/discord" "${CMAKE_CURRENT_BINARY_DIR}")
endfunction()


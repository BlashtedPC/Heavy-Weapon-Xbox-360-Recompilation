# heavy_weapon - ReXGlue Recompiled Project
#
# The SDK package provides rexglue_project and the rexglue_setup_* functions.

cmake_minimum_required(VERSION 3.25)
project(heavy_weapon LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Private exact packaged SDK only; no source-mode or alternate CMake registry fallback.
if (REXSDK_DIR OR NOT DEFINED HEAVY_WEAPON_SDK_ROOT)
  message(FATAL_ERROR "Use the reviewed private 0.16 SDK root, not an SDK source checkout")
endif ()
file(REAL_PATH "${HEAVY_WEAPON_SDK_ROOT}/lib/cmake/rexglue" _reviewed_rexglue_dir)
if (NOT EXISTS "${_reviewed_rexglue_dir}/rexglueConfig.cmake")
  message(FATAL_ERROR "Reviewed SDK config is missing")
endif ()
if (DEFINED rexglue_DIR)
  file(REAL_PATH "${rexglue_DIR}" _existing_rexglue_dir)
  if (NOT _existing_rexglue_dir STREQUAL _reviewed_rexglue_dir)
    message(FATAL_ERROR "Existing SDK CMake cache is not the reviewed directory")
  endif ()
endif ()
find_package(rexglue 0.16.0 EXACT REQUIRED CONFIG PATHS "${_reviewed_rexglue_dir}" NO_DEFAULT_PATH)
file(REAL_PATH "${rexglue_DIR}" _actual_rexglue_dir)
if (NOT _actual_rexglue_dir STREQUAL _reviewed_rexglue_dir OR NOT REXGLUE_VERSION_STRING STREQUAL "0.16.0")
  message(FATAL_ERROR "Resolved SDK is not the exact reviewed 0.16 package")
endif ()
rexglue_project(heavy_weapon OUTPUT_DIR generated/default)

# Host sources. src/main.cpp stays on the executable.
set(HEAVYWEAPON_HOST_SOURCES src/heavy_weapon_hooks.cpp)

# OBJECT and never STATIC, an archive drops the REX_EXPORT symbols.
add_library(heavy_weapon_common OBJECT ${HEAVYWEAPON_HOST_SOURCES})
rexglue_setup_host_library(heavy_weapon_common)

if (WIN32)
  add_executable(heavy_weapon WIN32 src/main.cpp)
else ()
  add_executable(heavy_weapon src/main.cpp)
endif ()

rexglue_setup_target(heavy_weapon)
target_link_libraries(heavy_weapon PRIVATE heavy_weapon_common)

include(host/AttachHud.cmake)
heavy_weapon_attach_hud(heavy_weapon)
include(host/AttachGuide.cmake)
heavy_weapon_attach_guide(heavy_weapon)
target_include_directories(heavy_weapon PRIVATE host/guide/guide-source/src host/career host/guide/guide-source/third_party)
target_sources(heavy_weapon PRIVATE host/career/hw_skins.cpp host/career/hw_music.cpp host/career/hw_signals.cpp host/career/hw_obs_server.cpp)
target_link_libraries(heavy_weapon PRIVATE SDL3::SDL3)

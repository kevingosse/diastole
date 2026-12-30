# Diastole's own engine: runs a package's script, lays it out and draws it without a browser.
# Works as part of a larger project and on its own. The tests are only built on its own.
cmake_minimum_required(VERSION 3.25)
project(dia_engine LANGUAGES C CXX)

if(PROJECT_IS_TOP_LEVEL)
  if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
  endif()
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
endif()

get_filename_component(TOOLCHAIN "${CMAKE_CURRENT_SOURCE_DIR}/../toolchain" ABSOLUTE)     # Blood refuses paths with ".."
set(DIASTOLE_TOOLCHAIN "${TOOLCHAIN}" CACHE PATH "Where Blood and QuickJS are")
# diastole_engine.dll with its import library. Empty: it's built from core/.
set(DIASTOLE_CORE "" CACHE PATH "A folder with a finished engine core")

# ---- QuickJS
set(QUICKJS "${DIASTOLE_TOOLCHAIN}/quickjs")
add_library(quickjs STATIC "${QUICKJS}/quickjs.c" "${QUICKJS}/libregexp.c" "${QUICKJS}/libunicode.c" "${QUICKJS}/dtoa.c")
target_include_directories(quickjs SYSTEM PUBLIC "${QUICKJS}")
target_compile_definitions(quickjs PRIVATE _CRT_SECURE_NO_WARNINGS WIN32_LEAN_AND_MEAN NOMINMAX)
if(MSVC)
  target_compile_options(quickjs PRIVATE /w /std:c11 /experimental:c11atomics /utf-8)
endif()

# ---- the core, written in Blood
if(DIASTOLE_CORE)
  set(CORE "${DIASTOLE_CORE}")
else()
  set(CORE "${CMAKE_CURRENT_BINARY_DIR}/core")
  file(MAKE_DIRECTORY "${CORE}")
  file(GLOB_RECURSE CORE_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/core/*.blood")
  list(FILTER CORE_SOURCES EXCLUDE REGEX "tests?\\.blood$")
  add_custom_command(OUTPUT "${CORE}/diastole_engine.dll" "${CORE}/diastole_engine.lib"
    COMMAND "${CMAKE_COMMAND}" -E env "BLOOD_CC=${DIASTOLE_TOOLCHAIN}/llvm/bin/clang.exe"
      "${DIASTOLE_TOOLCHAIN}/blood/bin/blood.exe" build --release --emit cdylib -o "${CORE}/diastole_engine.dll" --emit-header "${CORE}/diastole_engine.h"
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/core/engine"
    DEPENDS ${CORE_SOURCES}
    COMMENT "Building the engine core with Blood"
    VERBATIM)
endif()
add_custom_target(dia_core_built DEPENDS "${CORE}/diastole_engine.dll")
add_custom_command(TARGET dia_core_built POST_BUILD
  COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${CORE}/diastole_engine.dll" "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/diastole_engine.dll")

# ---- graphics, and what connects everything
add_subdirectory(win)

add_library(dia_engine STATIC
  script/canvas.cpp
  script/script.cpp
  script/thread_win.cpp
  host/document.cpp
  host/keys_win.cpp
  host/view_win.cpp)
target_compile_features(dia_engine PUBLIC cxx_std_20)
target_include_directories(dia_engine INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/..")   # for "engine/host/view.h"
target_compile_definitions(dia_engine PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
if(MSVC)
  target_compile_options(dia_engine PRIVATE /W4 /permissive- /utf-8 /Zc:__cplusplus /EHsc)
endif()
target_link_libraries(dia_engine PUBLIC dia_win PRIVATE quickjs dwmapi imm32 advapi32 "${CORE}/diastole_engine.lib")
add_dependencies(dia_engine dia_core_built)

if(PROJECT_IS_TOP_LEVEL)
  add_subdirectory(tests)
endif()

# The engine's graphics on Windows: Direct3D 11, DirectComposition and DirectWrite. The interface is gpu.h.
# Works as part of a larger project and on its own. The tests are only built on its own.
cmake_minimum_required(VERSION 3.25)
project(dia_win LANGUAGES CXX)

if(PROJECT_IS_TOP_LEVEL)
  if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
  endif()
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
endif()

add_library(dia_win STATIC
  atlas.cpp
  color_glyph.cpp
  contrast.cpp
  device.cpp
  fonts.cpp
  glyphs.cpp
  gpu.cpp
  images.cpp
  outline.cpp
  pool.cpp
  renderer.cpp
  shaper.cpp
  sheet.cpp
  timer.cpp
  unicode.cpp
  window.cpp
  words.cpp)
target_compile_features(dia_win PUBLIC cxx_std_20)
target_compile_definitions(dia_win PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
target_compile_options(dia_win PRIVATE /W4 /permissive- /utf-8 /Zc:__cplusplus /EHsc)
target_include_directories(dia_win PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/../include")
target_link_libraries(dia_win PUBLIC d3d11 dcomp dwrite dxgi ole32 user32 windowscodecs)

# Each entry point becomes a header with its bytecode, in an array of the same name.
find_program(DIA_FXC fxc REQUIRED
  HINTS "$ENV{WindowsSdkVerBinPath}/x64" "C:/Program Files (x86)/Windows Kits/10/bin/${CMAKE_VS_WINDOWS_TARGET_PLATFORM_VERSION}/x64")

function(add_shader file profile entry)
  set(source "${CMAKE_CURRENT_SOURCE_DIR}/shaders/${file}.hlsl")
  set(name "${file}_${entry}")
  set(header "${CMAKE_CURRENT_BINARY_DIR}/shaders/${name}.h")
  add_custom_command(OUTPUT "${header}"
    COMMAND "${DIA_FXC}" /nologo /O3 /WX /Qstrip_reflect /T ${profile} /E ${entry} /Vn ${name} /Fh "${header}" "${source}"
    DEPENDS "${source}" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/common.hlsli"
    COMMENT "Compiling shader ${name}"
    VERBATIM)
  target_sources(dia_win PRIVATE "${header}")
endfunction()

file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/shaders")
target_include_directories(dia_win PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/shaders")
add_shader(frame vs_5_0 vs_main)
add_shader(frame ps_5_0 ps_main)
add_shader(frame ps_5_0 ps_multiply)
add_shader(piece vs_5_0 vs_piece)
add_shader(piece ps_5_0 ps_piece)
add_shader(layer vs_5_0 vs_pass)
foreach(pass copy composite blend sheet sheet_blend blur color_matrix drop_shadow)
  add_shader(layer ps_5_0 ps_${pass})
endforeach()

if(PROJECT_IS_TOP_LEVEL)
  add_subdirectory(tests)
endif()

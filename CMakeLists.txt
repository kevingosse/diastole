# Builds every native part of Diastole. The easy way is build.cmd next to this file.
cmake_minimum_required(VERSION 3.25)
project(diastole LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Everything that runs ends up in one folder, with the C++ library built in, so that it works on any PC.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

set(DIASTOLE_WEBVIEW2 "${CMAKE_SOURCE_DIR}/toolchain/webview2" CACHE PATH "The WebView2 SDK: include/ and x64/")

# Diastole's own engine, for UIs without a browser. Its core is written in Blood, whose compiler is in toolchain/. Without
# this, web views draw everything.
option(DIASTOLE_ENGINE "Build Diastole's own engine, too" ON)

if(DIASTOLE_ENGINE AND WIN32)
  add_subdirectory(engine)
endif()
add_subdirectory(runtime)
add_subdirectory(demo/player)
add_subdirectory(tests/runtime)

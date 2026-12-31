# Builds every native part of Diastole. The easy way is build.cmd next to this file, or build.sh on macOS and Linux.
cmake_minimum_required(VERSION 3.25)
set(CMAKE_OSX_DEPLOYMENT_TARGET 15.0 CACHE STRING "The oldest macOS that can run it")  # the oldest one it's tested on
project(diastole LANGUAGES C CXX)
if(APPLE)
  enable_language(OBJCXX)
  set(CMAKE_OBJCXX_STANDARD 20)
  set(CMAKE_OBJCXX_STANDARD_REQUIRED ON)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Everything that runs ends up in one folder, with the C++ library built in, so that it works on any PC.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
if(NOT WIN32)
  # A library shows only what diastole.h promises, and programs find it next to them.
  set(CMAKE_CXX_VISIBILITY_PRESET hidden)
  set(CMAKE_OBJCXX_VISIBILITY_PRESET hidden)
  set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)
  set(CMAKE_POSITION_INDEPENDENT_CODE ON)
  if(APPLE)
    set(CMAKE_BUILD_RPATH "@executable_path")
  else()
    set(CMAKE_BUILD_RPATH "$ORIGIN")
  endif()
endif()
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# A second build that is only for tests. When C++ touches memory that isn't its own, the program ends and says where:
#   cmake -S . -B build/checked -G Ninja -DCMAKE_BUILD_TYPE=Release -DDIASTOLE_CHECKED=ON
#   cmake --build build/checked
#   node tests/runtime/run.mjs --bin build/checked/bin
# Targets with the property DIA_TRUSTED aren't checked themselves. QuickJS is one, because it would be five times slower.
option(DIASTOLE_CHECKED "Build the C++ parts with AddressSanitizer" OFF)
set(DIA_CHECK_THIS "$<NOT:$<BOOL:$<TARGET_PROPERTY:DIA_TRUSTED>>>")
if(DIASTOLE_CHECKED AND MSVC)
  add_compile_options("$<${DIA_CHECK_THIS}:/fsanitize=address>" /Zi)
  add_link_options(/debug /INCREMENTAL:NO)
  get_filename_component(DIA_COMPILER "${CMAKE_CXX_COMPILER}" DIRECTORY)
  file(COPY "${DIA_COMPILER}/clang_rt.asan_dynamic-x86_64.dll" "${DIA_COMPILER}/llvm-symbolizer.exe" DESTINATION "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}")
elseif(DIASTOLE_CHECKED)
  add_compile_options("$<${DIA_CHECK_THIS}:-fsanitize=address>" -fno-omit-frame-pointer -g)
  add_link_options(-fsanitize=address)
endif()

# The same code with symbols, for profilers.
option(DIASTOLE_SYMBOLS "Write symbols (.pdb) for everything" OFF)
if(DIASTOLE_SYMBOLS AND MSVC)
  add_compile_options(/Zi)
  add_link_options(/debug /INCREMENTAL:NO /OPT:REF /OPT:ICF)
endif()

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

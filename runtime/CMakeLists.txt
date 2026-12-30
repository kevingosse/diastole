# The runtime an app links to (diastole.dll), and the preview driver for the kit.

add_library(dia_options INTERFACE)
if(MSVC)
  target_compile_options(dia_options INTERFACE /W4 /permissive- /utf-8 /Zc:__cplusplus /EHsc)
else()
  target_compile_options(dia_options INTERFACE -Wall -Wextra)
endif()

# Portable: no system headers. macOS and the native engine use it as it is.
add_library(dia_core STATIC
  src/core/contract.cpp
  src/core/control.cpp
  src/core/json.cpp
  src/core/library.cpp
  src/core/package.cpp
  src/core/session.cpp
  src/core/sha256.cpp
  src/core/store.cpp)
target_link_libraries(dia_core PUBLIC dia_options)

if(WIN32)
  add_library(dia_web STATIC
    src/win/browser_folder.cpp
    src/win/util.cpp
    src/win/web_page.cpp)
  target_compile_definitions(dia_web PUBLIC UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_include_directories(dia_web SYSTEM PUBLIC "${DIASTOLE_WEBVIEW2}/include")
  target_link_libraries(dia_web PUBLIC dia_core "${DIASTOLE_WEBVIEW2}/x64/WebView2LoaderStatic.lib"
    advapi32 ole32 shell32 shlwapi user32 version)

  # The C library is the only thing an app sees: diastole.h, diastole.lib and diastole.dll.
  add_library(diastole SHARED
    src/win/announcement.cpp
    src/win/api.cpp
    src/win/pipe_server.cpp
    src/win/processes.cpp
    src/win/view.cpp
    src/win/web_surface.cpp)
  target_compile_definitions(diastole PRIVATE DIA_BUILDING)
  target_include_directories(diastole PUBLIC include)
  target_link_libraries(diastole PRIVATE dia_web kernel32 mincore)

  # Apps whose UIs are drawn by web views never load the engine, nor what it draws with.
  if(TARGET dia_engine)
    target_sources(diastole PRIVATE src/win/engine_surface.cpp)
    target_compile_definitions(diastole PRIVATE DIA_WITH_ENGINE)
    target_link_libraries(diastole PRIVATE dia_engine delayimp)
    foreach(dll diastole_engine d3d11 dcomp dwrite dxgi imm32 windowscodecs)
      target_link_options(diastole PRIVATE /DELAYLOAD:${dll}.dll)
    endforeach()
  endif()

  add_executable(diastole-preview preview/main.cpp preview/keys.cpp)
  target_link_libraries(diastole-preview PRIVATE dia_web)

  # Becomes diastole.exe in the standalone kit, see kit/pack.mjs
  add_executable(dia-launcher ../kit/launcher/diastole.cpp)
  target_link_libraries(dia-launcher PRIVATE dia_options)
  target_compile_definitions(dia-launcher PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
endif()

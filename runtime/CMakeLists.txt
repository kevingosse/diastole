# The runtime an app links to (diastole.dll), and the preview driver for the kit.

add_library(dia_options INTERFACE)
if(MSVC)
  target_compile_options(dia_options INTERFACE /W4 /permissive- /utf-8 /Zc:__cplusplus /EHsc)
else()
  target_compile_options(dia_options INTERFACE -Wall -Wextra)
endif()

# The heart of the runtime, written in Blood. On Windows it's a DLL that belongs next to diastole.dll, elsewhere a part of the
# library.
get_filename_component(TOOLCHAIN "${CMAKE_CURRENT_SOURCE_DIR}/../toolchain" ABSOLUTE)
set(DIASTOLE_TOOLCHAIN "${TOOLCHAIN}" CACHE PATH "Where Blood and QuickJS are")
include("${CMAKE_CURRENT_SOURCE_DIR}/../toolchain/blood.cmake")
set(CORE "${CMAKE_CURRENT_BINARY_DIR}/core")
dia_blood_library(diastole_core "${CMAKE_CURRENT_SOURCE_DIR}/core/api" "${CORE}" CPU generic PREFIX dia_core)
if(WIN32)
  set(CORE_LIBRARY "${CORE}/diastole_core.lib")
  add_custom_target(dia_runtime_core_built DEPENDS "${CORE}/diastole_core.dll")
  add_custom_command(TARGET dia_runtime_core_built POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${CORE}/diastole_core.dll" "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/diastole_core.dll")
else()
  set(CORE_LIBRARY "${CORE}/libdiastole_core.a")
  add_custom_target(dia_runtime_core_built DEPENDS "${CORE_LIBRARY}")
endif()

# The C++ side of it, and what the system parts and the preview program need, too. Portable: no system headers.
add_library(dia_core STATIC
  src/core.cpp
  src/core/json.cpp
  src/core/package.cpp
  src/core/sha256.cpp)
target_include_directories(dia_core PRIVATE "${CORE}")
target_link_libraries(dia_core PUBLIC dia_options "${CORE_LIBRARY}")
if(APPLE)
  target_link_options(dia_core PUBLIC "LINKER:-load_hidden,${CORE_LIBRARY}")  # diastole.h is all that an app may see
elseif(UNIX)
  target_link_options(dia_core PUBLIC LINKER:--exclude-libs,libdiastole_core.a)
endif()
add_dependencies(dia_core dia_runtime_core_built)

if(WIN32)
  add_library(dia_web STATIC
    src/web_common.cpp
    src/win/browser_folder.cpp
    src/win/util.cpp
    src/win/web_page.cpp)
  target_compile_definitions(dia_web PUBLIC UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_include_directories(dia_web SYSTEM PUBLIC "${DIASTOLE_WEBVIEW2}/include")
  target_link_libraries(dia_web PUBLIC dia_core "${DIASTOLE_WEBVIEW2}/x64/WebView2LoaderStatic.lib"
    advapi32 ole32 powrprof shell32 shlwapi user32 version wtsapi32)

  # The C library is the only thing an app sees: diastole.h, diastole.lib and diastole.dll.
  add_library(diastole SHARED
    src/announcement.cpp
    src/api.cpp
    src/view.cpp
    src/win/pipe_server.cpp
    src/win/platform.cpp
    src/win/processes.cpp
    src/win/web_surface.cpp
    src/win/win_view.cpp)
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

  add_executable(diastole-preview preview/driver.cpp preview/keys.cpp preview/win.cpp)
  target_link_libraries(diastole-preview PRIVATE dia_web)

  # Becomes diastole.exe in the standalone kit, see kit/pack.mjs
  add_executable(dia-launcher ../kit/launcher/diastole.cpp)
  target_link_libraries(dia-launcher PRIVATE dia_options)
  target_compile_definitions(dia-launcher PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
elseif(APPLE)
  option(DIASTOLE_APP_STORE "Leave out everything that the Mac App Store doesn't accept" OFF)

  add_library(dia_web STATIC
    src/web_common.cpp
    src/mac/picture.mm
    src/mac/web_page.mm)
  target_compile_options(dia_web PUBLIC $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>)
  target_compile_definitions(dia_web PRIVATE $<$<BOOL:${DIASTOLE_APP_STORE}>:DIA_PUBLIC_API_ONLY>)
  target_link_libraries(dia_web PUBLIC dia_core "-framework Cocoa" "-framework Network" "-framework QuartzCore"
    "-framework ScreenCaptureKit" "-framework WebKit")

  # The C library is the only thing an app sees: diastole.h and libdiastole.dylib.
  add_library(diastole SHARED
    src/announcement.cpp
    src/api.cpp
    src/view.cpp
    src/mac/mac_view.mm
    src/mac/platform.mm
    src/mac/processes.cpp
    src/mac/web_surface.mm
    src/posix/socket_server.cpp)
  target_compile_definitions(diastole PRIVATE DIA_BUILDING)
  target_include_directories(diastole PUBLIC include)
  target_link_libraries(diastole PRIVATE dia_web)

  add_executable(diastole-preview preview/driver.cpp preview/keys.cpp preview/mac.mm)
  target_link_libraries(diastole-preview PRIVATE dia_web)
else()
  # Linux: WebKitGTK's version for GTK 4. The app has to use GTK 4, too, because `parent` is a GtkWidget.
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(WEBKIT REQUIRED IMPORTED_TARGET webkitgtk-6.0>=2.46)

  add_library(dia_web STATIC
    src/web_common.cpp
    src/linux/wake_up.cpp
    src/linux/web_page.cpp)
  target_link_libraries(dia_web PUBLIC dia_core PkgConfig::WEBKIT)

  # The C library is the only thing an app sees: diastole.h and libdiastole.so.
  add_library(diastole SHARED
    src/announcement.cpp
    src/api.cpp
    src/view.cpp
    src/linux/holder.cpp
    src/linux/linux_view.cpp
    src/linux/platform.cpp
    src/linux/processes.cpp
    src/linux/web_surface.cpp
    src/posix/socket_server.cpp)
  target_compile_definitions(diastole PRIVATE DIA_BUILDING)
  target_include_directories(diastole PUBLIC include)
  target_link_libraries(diastole PRIVATE dia_web)

  # A Wayland display that nobody sees, for the previews and the tests. Not part of the library.
  pkg_check_modules(WAYLAND_SERVER REQUIRED IMPORTED_TARGET wayland-server xkbcommon)
  pkg_get_variable(WAYLAND_PROTOCOLS wayland-protocols pkgdatadir)
  pkg_get_variable(WAYLAND_SCANNER wayland-scanner wayland_scanner)
  set(DIA_PROTOCOLS ${CMAKE_CURRENT_BINARY_DIR}/protocols)
  file(MAKE_DIRECTORY ${DIA_PROTOCOLS})
  foreach(PROTOCOL stable/xdg-shell/xdg-shell stable/viewporter/viewporter staging/fractional-scale/fractional-scale-v1)
    get_filename_component(NAME ${PROTOCOL} NAME)
    set(FROM ${WAYLAND_PROTOCOLS}/${PROTOCOL}.xml)
    add_custom_command(
      OUTPUT ${DIA_PROTOCOLS}/${NAME}.c ${DIA_PROTOCOLS}/${NAME}-server-protocol.h
      COMMAND ${WAYLAND_SCANNER} private-code ${FROM} ${DIA_PROTOCOLS}/${NAME}.c
      COMMAND ${WAYLAND_SCANNER} server-header ${FROM} ${DIA_PROTOCOLS}/${NAME}-server-protocol.h
      DEPENDS ${FROM} VERBATIM)
    list(APPEND DIA_PROTOCOL_FILES ${DIA_PROTOCOLS}/${NAME}.c ${DIA_PROTOCOLS}/${NAME}-server-protocol.h)
  endforeach()
  add_library(dia_display STATIC preview/linux_display.cpp ${DIA_PROTOCOL_FILES})
  target_include_directories(dia_display PRIVATE ${DIA_PROTOCOLS})
  target_link_libraries(dia_display PUBLIC dia_options PkgConfig::WAYLAND_SERVER)

  add_executable(diastole-preview preview/driver.cpp preview/keys.cpp preview/linux.cpp)
  target_link_libraries(diastole-preview PRIVATE dia_web dia_display)
endif()

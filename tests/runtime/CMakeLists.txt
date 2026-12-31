# Run everything with: node tests/runtime/run.mjs

add_executable(dia-core-tests native/core_tests.cpp native/session_tests.cpp)
target_link_libraries(dia-core-tests PRIVATE dia_core)

if(APPLE)
  add_library(dia-poke SHARED native/poke_mac.mm)
  target_compile_options(dia-poke PRIVATE -fobjc-arc)
  target_link_libraries(dia-poke PRIVATE "-framework Cocoa" "-framework WebKit")

  add_executable(dia-runtime-tests native/runtime_tests.cpp native/frame_watch_mac.mm native/test_window_mac.mm)
  target_compile_options(dia-runtime-tests PRIVATE $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>)
  target_link_libraries(dia-runtime-tests PRIVATE diastole dia_core "-framework Cocoa" "-framework WebKit" "-framework CoreMedia" "-framework CoreVideo"
    "-framework QuartzCore" "-framework ScreenCaptureKit")

  add_executable(dia-screen native/screen_mac.mm)
  target_compile_options(dia-screen PRIVATE -fobjc-arc)
  target_link_libraries(dia-screen PRIVATE "-framework Cocoa")
endif()
if(UNIX AND NOT APPLE)
  # Goes into the demo app with LD_PRELOAD. It uses the GTK that's there, and none if there is none.
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(GTK4 REQUIRED IMPORTED_TARGET gtk4)
  add_library(dia-poke SHARED native/poke_linux.cpp)
  target_include_directories(dia-poke PRIVATE ${GTK4_INCLUDE_DIRS})
  target_link_libraries(dia-poke PRIVATE dia_display)
  target_link_options(dia-poke PRIVATE -Wl,-z,lazy)
endif()
if(NOT WIN32)
  return()
endif()

add_executable(dia-runtime-tests native/runtime_tests.cpp native/frame_watch.cpp native/test_window_win.cpp native/window_tools.cpp
  ../../runtime/src/win/processes.cpp ../../demo/player/player.manifest)
target_link_libraries(dia-runtime-tests PRIVATE diastole dia_core windowsapp d3d11 dxgi user32 gdi32 powrprof wtsapi32)
target_compile_definitions(dia-runtime-tests PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)

add_executable(dia-poke native/poke.cpp native/window_tools.cpp)
target_link_libraries(dia-poke PRIVATE user32)
target_compile_definitions(dia-poke PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(dia-poke PRIVATE dia_options)

add_executable(dia-hidden native/hidden_desktop.cpp)
target_link_libraries(dia-hidden PRIVATE dia_options user32)
target_link_options(dia-hidden PRIVATE /ENTRY:wmainCRTStartup)

# See scenarios/no-graphics.mjs
add_library(dia-no-graphics SHARED native/no_graphics.cpp)
target_link_libraries(dia-no-graphics PRIVATE dia_options)

# Shows any UI in the real runtime, to measure it
add_executable(diastole-bench WIN32 ../bench/bench_app.cpp ../../demo/player/player.manifest)
target_link_libraries(diastole-bench PRIVATE diastole user32 shell32)
target_compile_definitions(diastole-bench PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)

if(DIASTOLE_ENGINE)
  add_executable(dia-repaint native/repaint_test.cpp ../../engine/win/tests/png.cpp)
  target_link_libraries(dia-repaint PRIVATE dia_options dia_engine)
  target_compile_definitions(dia-repaint PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
endif()

# Measures a finished diastole.dll the way an app sees it, see the file
add_executable(dia-app-bench ../bench/app_bench.cpp)
target_link_libraries(dia-app-bench PRIVATE dia_options user32)
target_compile_definitions(dia-app-bench PRIVATE NOMINMAX)

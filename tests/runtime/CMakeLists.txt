# Run everything with: node tests/runtime/run.mjs

add_executable(dia-core-tests native/core_tests.cpp)
target_link_libraries(dia-core-tests PRIVATE dia_core)

add_executable(dia-runtime-tests native/runtime_tests.cpp native/frame_watch.cpp native/window_tools.cpp)
target_link_libraries(dia-runtime-tests PRIVATE diastole dia_core windowsapp d3d11 dxgi user32 gdi32)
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

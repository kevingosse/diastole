function(add_dia_win_test name)
  add_executable(${name} ${ARGN} canvas.cpp png.cpp scenes.cpp)
  target_compile_definitions(${name} PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS
    DIA_REFERENCE_FOLDER="${CMAKE_CURRENT_SOURCE_DIR}/reference")
  target_compile_options(${name} PRIVATE /W4 /permissive- /utf-8 /Zc:__cplusplus /EHsc)
  target_link_libraries(${name} PRIVATE dia_win crypt32)
endfunction()

add_dia_win_test(dia_win_tests compare.cpp)
add_dia_win_test(dia_win_shaping_tests shaping.cpp)
add_dia_win_test(dia_win_window_tests window.cpp)
target_link_libraries(dia_win_window_tests PRIVATE dwmapi)
add_dia_win_test(dia_win_fuzz fuzz.cpp)
add_dia_win_test(dia_win_bench bench.cpp)

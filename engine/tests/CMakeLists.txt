# window: runs one UI in the engine without an app. Its messages, actions and options are described in window.cpp.
add_executable(window window.cpp ../win/tests/png.cpp)
target_compile_definitions(window PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
target_compile_options(window PRIVATE /W4 /permissive- /utf-8 /Zc:__cplusplus /EHsc)
target_link_libraries(window PRIVATE dia_engine psapi)

add_executable(script_test script_test.cpp)
target_compile_definitions(script_test PRIVATE NOMINMAX _CRT_SECURE_NO_WARNINGS)
target_compile_options(script_test PRIVATE /W3 /permissive- /utf-8 /Zc:__cplusplus /EHsc)
target_link_libraries(script_test PRIVATE dia_engine)

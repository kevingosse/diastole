# The demo app. It uses nothing of Diastole but diastole.h.
#
# contract.json comes from app.host.ts: node kit/src/cli.mjs contract demo/player/app.host.ts

if(WIN32)
  add_executable(diastole-player WIN32 main.cpp player.cpp ticker.cpp player.rc player.manifest)
  target_compile_definitions(diastole-player PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_compile_options(diastole-player PRIVATE $<$<COMPILE_LANGUAGE:CXX>:/W4 /permissive- /utf-8>)
  target_link_libraries(diastole-player PRIVATE diastole user32 gdi32 shell32)
  set_property(SOURCE player.rc APPEND PROPERTY OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/contract.json")
else()
  file(READ contract.json CONTRACT)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS contract.json)
  configure_file(contract.cpp.in contract.cpp @ONLY)
  add_executable(diastole-player player.cpp "${CMAKE_CURRENT_BINARY_DIR}/contract.cpp")
  target_link_libraries(diastole-player PRIVATE diastole)
  if(APPLE)
    target_sources(diastole-player PRIVATE main.mm)
    target_compile_options(diastole-player PRIVATE $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>)
    target_link_libraries(diastole-player PRIVATE "-framework Cocoa")
  else()
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(GTK4 REQUIRED IMPORTED_TARGET gtk4)
    target_sources(diastole-player PRIVATE main_gtk.cpp)
    target_compile_options(diastole-player PRIVATE -Wall -Wextra)
    target_link_libraries(diastole-player PRIVATE PkgConfig::GTK4)
  endif()
endif()

# The UI that ships with it, built by the kit.
find_program(NODE node REQUIRED)
set(ui "${CMAKE_CURRENT_SOURCE_DIR}/uis/ostinato")
set(kit "${CMAKE_SOURCE_DIR}/kit")
file(GLOB_RECURSE ui_sources CONFIGURE_DEPENDS "${ui}/*" "${kit}/src/*" "${kit}/web/*" "${kit}/engine/*")
add_custom_command(OUTPUT "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/player.dia"
  COMMAND "${NODE}" "${kit}/src/cli.mjs" build --out "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/player.dia" "${ui}"
  DEPENDS ${ui_sources} app.host.ts VERBATIM)
add_custom_target(player-ui ALL DEPENDS "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/player.dia")

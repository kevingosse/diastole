# Building a library from a Blood package:
#
#   dia_blood_library(<name> <folder of the package> <folder for the results> [CPU <name>] [PREFIX <name>])
#
# makes <name>.h and <name>.dll with <name>.lib in there, and makes them again when a .blood file of the same workspace
# changes. On macOS and Linux it's lib<name>.a instead: Blood can only link statically there, not on Windows.
# CPU: "generic" runs on every 64-bit PC. Without it, Blood's default needs AVX2.
# PREFIX: what the functions of Blood's own runtime are called, like blood_last_trap_code. Two such DLLs in one program need
# different names.
#
# DIASTOLE_TOOLCHAIN must be the folder with blood/, and on Windows with llvm/. The others need a clang in the PATH.

# Blood links with msvcrt.lib and vcruntime.lib, and offers no choice. Such a DLL needs VCRUNTIME140.dll, which doesn't come
# with Windows. So the linker finds other libraries under these names: the static ones. The universal C runtime stays a DLL,
# because every Windows since version 10 has it. Microsoft calls this mix the hybrid CRT.
function(dia_blood_libraries out)
  set(folder "${CMAKE_BINARY_DIR}/blood-libraries")
  foreach(pair msvcrt=libcmt vcruntime=libvcruntime libucrt=ucrt)
    string(REPLACE "=" ";" pair ${pair})
    list(GET pair 0 name)
    list(GET pair 1 real)
    find_file(DIA_${real} ${real}.lib PATHS ENV LIB NO_DEFAULT_PATH REQUIRED)
    mark_as_advanced(DIA_${real})
    configure_file("${DIA_${real}}" "${folder}/${name}.lib" COPYONLY)
  endforeach()
  set(${out} "${folder}" PARENT_SCOPE)
endfunction()

function(dia_blood_library name package results)
  cmake_parse_arguments(PARSE_ARGV 3 option "" "CPU;PREFIX" "")
  get_filename_component(package "${package}" ABSOLUTE)  # Blood refuses paths with ".."
  get_filename_component(workspace "${package}" DIRECTORY)
  file(MAKE_DIRECTORY "${results}")
  file(GLOB_RECURSE sources CONFIGURE_DEPENDS "${workspace}/*.blood")
  list(FILTER sources EXCLUDE REGEX "tests?\\.blood$")

  if(WIN32)
    set(blood "${DIASTOLE_TOOLCHAIN}/blood/bin/blood.exe")
    set(clang "${DIASTOLE_TOOLCHAIN}/llvm/bin/clang.exe")
    set(kind cdylib)
    set(files "${results}/${name}.dll" "${results}/${name}.lib")
  else()
    set(blood "${DIASTOLE_TOOLCHAIN}/blood/blood")
    find_program(DIA_CLANG clang REQUIRED)
    set(clang "${DIA_CLANG}")
    set(kind staticlib)
    set(files "${results}/lib${name}.a")
  endif()
  list(GET files 0 file)
  set(environment "BLOOD_CC=${clang}")
  if(option_CPU)
    list(APPEND environment "BLOOD_CPU=${option_CPU}")
  endif()
  set(options)
  if(option_PREFIX)
    list(APPEND options --rt-prefix "${option_PREFIX}")
  endif()
  if(DIASTOLE_SYMBOLS)
    list(APPEND options --symbols)
  endif()
  if(MSVC)
    dia_blood_libraries(libraries)
    list(APPEND environment --modify "LIB=path_list_prepend:${libraries}")
  endif()
  add_custom_command(OUTPUT ${files}
    COMMAND "${CMAKE_COMMAND}" -E env ${environment}
      "${blood}" build --release --emit ${kind} -o "${file}" --emit-header "${results}/${name}.h" ${options}
    WORKING_DIRECTORY "${package}"
    DEPENDS ${sources}
    COMMENT "Building ${name} with Blood"
    VERBATIM)
endfunction()

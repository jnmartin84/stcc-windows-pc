cmake_minimum_required(VERSION 3.20)
project(stcc LANGUAGES C)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

find_package(PkgConfig REQUIRED)
pkg_check_modules(SDL2 REQUIRED IMPORTED_TARGET sdl2>=2.0.18)
find_package(OpenGL REQUIRED)

file(GLOB SOURCES CONFIGURE_DEPENDS
  src/game/*.c
  src/game/precision/*.c
  src/platform/*.c)
add_executable(stcc ${SOURCES})
target_compile_features(stcc PRIVATE c_std_11)
target_include_directories(stcc PRIVATE src)
target_link_libraries(stcc PRIVATE PkgConfig::SDL2 OpenGL::GL)
if(UNIX AND NOT APPLE)
  target_link_libraries(stcc PRIVATE m)
endif()

if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(stcc PRIVATE
    -Wall -Wextra -Wpedantic -fsigned-char -fwrapv -fno-strict-aliasing
    -ffp-contract=off -ffunction-sections -fdata-sections -fvisibility=hidden)
  # Trigonometry sets its own rounding mode around the calls to libm.
  set_source_files_properties(src/game/precision/trig.c PROPERTIES COMPILE_OPTIONS
    "-frounding-math;-fno-builtin-sin;-fno-builtin-cos;-fno-builtin-atan2")
  if(APPLE)
    target_link_options(stcc PRIVATE -Wl,-dead_strip)
  elseif(UNIX)
    target_link_options(stcc PRIVATE -Wl,--gc-sections)
  endif()
endif()

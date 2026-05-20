cmake_minimum_required(VERSION 3.16)

project(ti99sim VERSION 0.16.0 LANGUAGES CXX)

option(TI99SIM_BUILD_CONSOLE "Build console frontend" ON)
option(TI99SIM_BUILD_SDL "Build SDL frontend" ON)
option(TI99SIM_BUILD_UTILS "Build utility tools" ON)
option(TI99SIM_ENABLE_LOGGER "Enable logger instrumentation" OFF)
option(TI99SIM_OUTPUT_IN_SOURCE "Place built binaries in the source bin/ dir" OFF)

set(TI99SIM_DATA_DIR "" CACHE PATH "Default data directory compiled into TI_DATA_DIR.")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(_runtime_output_dir "${CMAKE_BINARY_DIR}/bin")
if(TI99SIM_OUTPUT_IN_SOURCE)
  set(_runtime_output_dir "${PROJECT_SOURCE_DIR}/bin")
endif()
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${_runtime_output_dir}")
foreach(_cfg Debug Release RelWithDebInfo MinSizeRel)
  set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_${_cfg} "${_runtime_output_dir}")
endforeach()

set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
foreach(_cfg Debug Release RelWithDebInfo MinSizeRel)
  set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY_${_cfg} "${CMAKE_BINARY_DIR}/lib")
endforeach()

add_library(ti99sim_options INTERFACE)
target_include_directories(ti99sim_options INTERFACE "${PROJECT_SOURCE_DIR}/include")

if(WIN32)
  target_compile_definitions(ti99sim_options INTERFACE OS_WINDOWS)
elseif(APPLE)
  target_compile_definitions(ti99sim_options INTERFACE OS_MACOSX)
elseif(UNIX)
  target_compile_definitions(ti99sim_options INTERFACE OS_LINUX)
endif()

target_compile_definitions(ti99sim_options INTERFACE $<$<CONFIG:Debug>:DEBUG>)

if(TI99SIM_ENABLE_LOGGER)
  target_compile_definitions(ti99sim_options INTERFACE LOGGER _REENTRANT $<$<CONFIG:Debug>:DEBUG_LOGGER>)
endif()

if(TI99SIM_DATA_DIR)
  target_compile_definitions(ti99sim_options INTERFACE TI_DATA_DIR="${TI99SIM_DATA_DIR}")
endif()

if(MSVC)
  target_compile_options(ti99sim_options INTERFACE /W4 /EHsc /J)
else()
  target_compile_options(ti99sim_options INTERFACE
    -fno-strict-aliasing
    -fexceptions
    -fPIC
    -fdata-sections
    -ffunction-sections
    -funsigned-char
    -Wall
    -Wextra
    -Wno-unused-parameter
    -Wno-missing-field-initializers
    -Wno-implicit-fallthrough
    -Wno-uninitialized
    -Wcast-qual
    -Wno-deprecated-declarations
    $<$<CONFIG:Debug>:-O0;-g3>
    $<$<CONFIG:Release>:-O3;-g3;-fomit-frame-pointer>
  )
  target_link_options(ti99sim_options INTERFACE
    $<$<CONFIG:Debug>:-g3>
    $<$<CONFIG:Release>:-O3;-g3>
  )
  if(UNIX)
    target_link_options(ti99sim_options INTERFACE -rdynamic)
  endif()
endif()

find_package(OpenSSL REQUIRED)
find_package(Threads REQUIRED)

if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND CMAKE_CXX_COMPILER_VERSION VERSION_LESS 9)
  target_link_libraries(ti99sim_options INTERFACE stdc++fs)
endif()

set(SDL2_TARGET "")
set(SDL2MAIN_TARGET "")
if(TI99SIM_BUILD_SDL OR TI99SIM_BUILD_UTILS)
  find_package(SDL2 CONFIG QUIET)
  if(TARGET SDL2::SDL2)
    set(SDL2_TARGET SDL2::SDL2)
    if(TARGET SDL2::SDL2main)
      set(SDL2MAIN_TARGET SDL2::SDL2main)
    endif()
  else()
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
      pkg_check_modules(SDL2_PKG QUIET sdl2)
    endif()
    if(SDL2_PKG_FOUND)
      add_library(SDL2::SDL2 INTERFACE IMPORTED)
      target_include_directories(SDL2::SDL2 INTERFACE ${SDL2_PKG_INCLUDE_DIRS})
      target_link_libraries(SDL2::SDL2 INTERFACE ${SDL2_PKG_LIBRARIES})
      target_compile_options(SDL2::SDL2 INTERFACE ${SDL2_PKG_CFLAGS_OTHER})
      set(SDL2_TARGET SDL2::SDL2)
    else()
      find_package(SDL2 REQUIRED)
      if(TARGET SDL2::SDL2)
        set(SDL2_TARGET SDL2::SDL2)
        if(TARGET SDL2::SDL2main)
          set(SDL2MAIN_TARGET SDL2::SDL2main)
        endif()
      else()
        add_library(SDL2::SDL2 INTERFACE IMPORTED)
        set_target_properties(SDL2::SDL2 PROPERTIES
          INTERFACE_INCLUDE_DIRECTORIES "${SDL2_INCLUDE_DIRS}"
          INTERFACE_LINK_LIBRARIES "${SDL2_LIBRARIES}"
        )
        set(SDL2_TARGET SDL2::SDL2)
      endif()
    endif()
  endif()
endif()

set(SDL2_EXTRA_LIBS "")
if(APPLE)
  find_library(COCOA_FRAMEWORK Cocoa)
  find_library(OBJC_LIBRARY objc)
  list(APPEND SDL2_EXTRA_LIBS ${COCOA_FRAMEWORK} ${OBJC_LIBRARY})
endif()

set(TI99SIM_RT_LIB "")
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  set(TI99SIM_RT_LIB rt)
endif()

set(TI_CORE_SOURCES
  src/core/cBaseObject.cpp
  src/core/bitstream.cpp
  src/core/cartridge.cpp
  src/core/cf7+.cpp
  src/core/compress.cpp
  src/core/decode-fm.cpp
  src/core/decode-mfm.cpp
  src/core/decode-lzw.cpp
  src/core/encode-fm.cpp
  src/core/encode-mfm.cpp
  src/core/device.cpp
  src/core/device-support.cpp
  src/core/disassemble.cpp
  src/core/disk-sector.cpp
  src/core/disk-track.cpp
  src/core/disk-image.cpp
  src/core/disk-media.cpp
  src/core/disk-serializer.cpp
  src/core/disk-serializer-anadisk.cpp
  src/core/disk-serializer-cf7+.cpp
  src/core/disk-serializer-hfe.cpp
  src/core/disk-serializer-pc99.cpp
  src/core/disk-serializer-v9t9.cpp
  src/core/file-system.cpp
  src/core/file-system-arc.cpp
  src/core/file-system-disk.cpp
  src/core/file-system-pseudo.cpp
  src/core/fileio.cpp
  src/core/encode-lzw.cpp
  src/core/opcodes.cpp
  src/core/option.cpp
  src/core/stateobject.cpp
  src/core/support.cpp
  src/core/ti-disk.cpp
  src/core/ti-pcard.cpp
  src/core/ti994a.cpp
  src/core/ti994a-gk.cpp
  src/core/tms5220.cpp
  src/core/tms9900.cpp
  src/core/tms9901.cpp
  src/core/tms9918a.cpp
  src/core/tms9919.cpp
)

add_library(ti_core STATIC ${TI_CORE_SOURCES})
target_link_libraries(ti_core PUBLIC ti99sim_options OpenSSL::Crypto)
set_target_properties(ti_core PROPERTIES OUTPUT_NAME "ti-core" PREFIX "")

add_library(ti_gpl OBJECT src/console/gpl.cpp)
target_link_libraries(ti_gpl PRIVATE ti99sim_options)

if(TI99SIM_BUILD_SDL OR TI99SIM_BUILD_UTILS)
  add_library(ti_sdl_audio OBJECT src/sdl/tms9919-sdl.cpp)
  target_link_libraries(ti_sdl_audio PRIVATE ti99sim_options ${SDL2_TARGET})
endif()

if(TI99SIM_BUILD_CONSOLE)
  add_executable(ti99sim_console
    src/console/screenio.cpp
    src/console/ti-main.cpp
    src/console/ti994a-console.cpp
    src/console/tms9918a-console.cpp
    $<TARGET_OBJECTS:ti_gpl>
  )
  set_target_properties(ti99sim_console PROPERTIES OUTPUT_NAME "ti99sim-console")
  target_link_libraries(ti99sim_console PRIVATE ti_core Threads::Threads)
  if(TI99SIM_RT_LIB)
    target_link_libraries(ti99sim_console PRIVATE ${TI99SIM_RT_LIB})
  endif()
endif()

if(TI99SIM_BUILD_SDL)
  add_executable(ti99sim_sdl
    src/sdl/main.cpp
    src/sdl/bitmap.cpp
    src/sdl/tms9918a-sdl.cpp
    src/sdl/ti994a-sdl.cpp
    $<TARGET_OBJECTS:ti_sdl_audio>
  )
  set_target_properties(ti99sim_sdl PROPERTIES OUTPUT_NAME "ti99sim-sdl")
  target_link_libraries(ti99sim_sdl PRIVATE ti_core ${SDL2_TARGET} Threads::Threads ${SDL2_EXTRA_LIBS})
  if(WIN32 AND SDL2MAIN_TARGET)
    target_link_libraries(ti99sim_sdl PRIVATE ${SDL2MAIN_TARGET})
  endif()
endif()

if(TI99SIM_BUILD_UTILS)
  add_executable(ti_tool_itest src/util/itest.cpp)
  set_target_properties(ti_tool_itest PROPERTIES OUTPUT_NAME "ti-itest")
  target_link_libraries(ti_tool_itest PRIVATE ti_core Threads::Threads ${TI99SIM_RT_LIB})

  add_executable(ti_tool_catalog src/util/catalog.cpp)
  set_target_properties(ti_tool_catalog PROPERTIES OUTPUT_NAME "catalog")
  target_link_libraries(ti_tool_catalog PRIVATE ti_core Threads::Threads ${TI99SIM_RT_LIB})

  add_executable(ti_tool_convert_ctg src/util/convert.cpp)
  set_target_properties(ti_tool_convert_ctg PROPERTIES OUTPUT_NAME "convert-ctg")
  target_link_libraries(ti_tool_convert_ctg PRIVATE ti_core Threads::Threads ${TI99SIM_RT_LIB})

  add_executable(ti_tool_decode src/util/decode.cpp)
  set_target_properties(ti_tool_decode PROPERTIES OUTPUT_NAME "decode")
  target_link_libraries(ti_tool_decode PRIVATE ti_core Threads::Threads ${TI99SIM_RT_LIB})

  add_executable(ti_tool_disk src/util/disk.cpp)
  set_target_properties(ti_tool_disk PROPERTIES OUTPUT_NAME "disk")
  target_link_libraries(ti_tool_disk PRIVATE ti_core Threads::Threads ${TI99SIM_RT_LIB})

  add_executable(ti_tool_dumpcpu src/util/dumpcpu.cpp)
  set_target_properties(ti_tool_dumpcpu PROPERTIES OUTPUT_NAME "dumpcpu")
  target_link_libraries(ti_tool_dumpcpu PRIVATE ti_core Threads::Threads ${TI99SIM_RT_LIB})

  add_executable(ti_tool_dumpgrom src/util/dumpgrom.cpp $<TARGET_OBJECTS:ti_gpl>)
  set_target_properties(ti_tool_dumpgrom PROPERTIES OUTPUT_NAME "dumpgrom")
  target_link_libraries(ti_tool_dumpgrom PRIVATE ti_core Threads::Threads ${TI99SIM_RT_LIB})

  add_executable(ti_tool_dumpspch src/util/dumpspch.cpp)
  set_target_properties(ti_tool_dumpspch PROPERTIES OUTPUT_NAME "dumpspch")
  target_link_libraries(ti_tool_dumpspch PRIVATE ti_core Threads::Threads ${TI99SIM_RT_LIB})

  add_executable(ti_tool_list src/util/list.cpp)
  set_target_properties(ti_tool_list PROPERTIES OUTPUT_NAME "list")
  target_link_libraries(ti_tool_list PRIVATE ti_core Threads::Threads ${TI99SIM_RT_LIB})

  add_executable(ti_tool_mkcart src/util/mkcart.cpp)
  set_target_properties(ti_tool_mkcart PROPERTIES OUTPUT_NAME "mkcart")
  target_link_libraries(ti_tool_mkcart PRIVATE ti_core Threads::Threads ${TI99SIM_RT_LIB})

  add_executable(ti_tool_mkspch src/util/mkspch.cpp)
  set_target_properties(ti_tool_mkspch PROPERTIES OUTPUT_NAME "mkspch")
  target_link_libraries(ti_tool_mkspch PRIVATE ti_core Threads::Threads ${TI99SIM_RT_LIB})

  add_executable(ti_tool_say
    src/util/say.cpp
    $<TARGET_OBJECTS:ti_sdl_audio>
  )
  set_target_properties(ti_tool_say PROPERTIES OUTPUT_NAME "say")
  target_link_libraries(ti_tool_say PRIVATE ti_core ${SDL2_TARGET} Threads::Threads ${SDL2_EXTRA_LIBS})
  if(WIN32 AND SDL2MAIN_TARGET)
    target_link_libraries(ti_tool_say PRIVATE ${SDL2MAIN_TARGET})
  endif()
endif()

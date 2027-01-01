cmake_minimum_required(VERSION 3.20)
project(within LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

option(WITHIN_DEV "Read the settings for debugging and tests from the environment" OFF)
if(WITHIN_DEV)
  add_compile_definitions(WITHIN_DEV)
endif()
option(WITHIN_SANITIZE "Build everything with ASan and UBSan" OFF)
option(WITHIN_ATOMIC_RC "Atomic refcounts, for measuring the cost" OFF)

if(MSVC)
  add_compile_options(/W4)
else()
  add_compile_options(-Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wno-sign-conversion)
  # Element arrays are raw words moved with memmove and viewed as Value, which is that word.
  add_compile_options(-fno-strict-aliasing)
endif()

# Before the subdirectories, so a sibling library is instrumented the same way.
if(WITHIN_SANITIZE)
  add_compile_options(-fsanitize=address,undefined -fno-sanitize-recover=undefined
                      -fno-omit-frame-pointer -g)
  add_link_options(-fsanitize=address,undefined)
  # A pooled block is invisible to ASan: a use after free would read a recycled header in silence.
  add_compile_definitions(WITHIN_NO_POOL WITHIN_NO_SIGNAL_GUARD_BUILD WITHIN_SANITIZED)
  # net and proto read WITHIN_SANITIZE as a list of sanitizer names for their own flags; this ON would
  # become -fsanitize=ON. The global flags above already reach them, so shadow it with an empty list.
  set(WITHIN_SANITIZE "")
endif()

include(CTest)

add_library(within_core STATIC
  core/datum.cpp
  core/heap.cpp
  core/list.cpp
  core/string_table.cpp)
target_include_directories(within_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
find_package(Threads REQUIRED)
target_link_libraries(within_core PUBLIC Threads::Threads)
if(WITHIN_ATOMIC_RC)
  target_compile_definitions(within_core PUBLIC WITHIN_ATOMIC_RC=1)
endif()
add_library(within::core ALIAS within_core)

foreach(dir dmb net proto sqlitedb netclient)
  if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/${dir}/CMakeLists.txt)
    add_subdirectory(${dir})
  endif()
endforeach()
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/ss14/CMakeLists.txt)
  add_subdirectory(ss14)
endif()

# The interpreter needs core and dmb already defined, so it is added after the siblings.
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/vm/CMakeLists.txt)
  add_subdirectory(vm)
endif()

# The game layer sits on the interpreter and the wire, so it comes after both.
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/game/CMakeLists.txt AND TARGET within_vm AND TARGET within_net AND TARGET within_proto)
  add_subdirectory(game)

  add_executable(within_d within_d.cpp)
  target_link_libraries(within_d PRIVATE within_game)
  if(TARGET within_sqlitedb)
    target_link_libraries(within_d PRIVATE within_sqlitedb)
    target_compile_definitions(within_d PRIVATE WITHIN_HAVE_SQLITE=1)
  endif()
  if(TARGET within_netclient)
    target_link_libraries(within_d PRIVATE within_netclient)
    target_compile_definitions(within_d PRIVATE WITHIN_HAVE_NETCLIENT=1)
  endif()
  if(TARGET within_ss14)
    target_link_libraries(within_d PRIVATE within_ss14)
    target_compile_definitions(within_d PRIVATE WITHIN_HAVE_SS14=1)
  endif()
endif()

option(WITHIN_JPEG "Enable JPEG pixel reads when libjpeg is installed" ON)
if(WITHIN_JPEG AND TARGET within_vm)
  add_subdirectory(jpeg)
endif()

if(BUILD_TESTING)
  function(within_add_test name)
    add_executable(${name} ${ARGN})
    target_link_libraries(${name} PRIVATE within_core)
    add_test(NAME ${name} COMMAND ${name})
  endfunction()

  within_add_test(core_value_test core/tests/value_test.cpp)
  within_add_test(core_string_test core/tests/string_test.cpp)
  within_add_test(core_list_test core/tests/list_test.cpp)
  within_add_test(core_datum_test core/tests/datum_test.cpp)
  within_add_test(core_refcount_test core/tests/refcount_test.cpp)
  within_add_test(core_stress_test core/tests/stress_test.cpp)
endif()

add_executable(core_bench core/bench/core_bench.cpp)
target_link_libraries(core_bench PRIVATE within_core)

cmake_minimum_required(VERSION 3.20)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  project(within_dmb LANGUAGES CXX)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(within_dmb STATIC
  bytecode.cpp
  cipher.cpp
  dmb.cpp
  dump.cpp
  file.cpp
  lists.cpp
  map.cpp
  modtype.cpp
  procs.cpp
  rsc.cpp
  skin.cpp
  verbs.cpp
  world.cpp)
target_include_directories(within_dmb PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(within_dmb PRIVATE -Wall -Wextra -ffp-contract=off)

add_executable(within_dmbdump tools/dmbdump.cpp)
target_link_libraries(within_dmbdump PRIVATE within_dmb)

# Sanitizers: -DWITHIN_DMB_SANITIZE=ON builds the library, dump tool and tests with ASan+UBSan.
option(WITHIN_DMB_SANITIZE "ASan/UBSan for within_dmb" OFF)
if(WITHIN_DMB_SANITIZE)
  foreach(t within_dmb within_dmbdump)
    target_compile_options(${t} PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(${t} PRIVATE -fsanitize=address,undefined)
  endforeach()
endif()

include(CTest)
if(BUILD_TESTING)
  add_executable(within_dmb_tests tests/test_dmb.cpp)
  target_link_libraries(within_dmb_tests PRIVATE within_dmb)
  if(WITHIN_DMB_SANITIZE)
    target_compile_options(within_dmb_tests PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(within_dmb_tests PRIVATE -fsanitize=address,undefined)
  endif()
  target_compile_definitions(within_dmb_tests PRIVATE WITHIN_DMB_DATA="${CMAKE_CURRENT_SOURCE_DIR}/tests/data")
  add_test(NAME within_dmb_tests COMMAND within_dmb_tests)
endif()

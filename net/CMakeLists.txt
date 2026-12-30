cmake_minimum_required(VERSION 3.20)
if(NOT DEFINED PROJECT_NAME OR PROJECT_NAME STREQUAL "")
  project(within_net LANGUAGES CXX)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(WITHIN_SANITIZE "" CACHE STRING "sanitizers for within_net targets, e.g. address;undefined")
option(WITHIN_NET_TESTS "build within/net tests" ON)

add_library(within_net STATIC
  cipher.cpp frame.cpp resid.cpp datagram.cpp link.cpp login.cpp server.cpp
  hublink.cpp transport_epoll.cpp platform_posix.cpp)
target_include_directories(within_net PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(within_net PRIVATE -Wall -Wextra)
find_package(Threads REQUIRED)
target_link_libraries(within_net PUBLIC Threads::Threads)

function(within_net_sanitize tgt)
  if(WITHIN_SANITIZE)
    string(REPLACE ";" "," _san "${WITHIN_SANITIZE}")
    target_compile_options(${tgt} PRIVATE -fsanitize=${_san} -fno-omit-frame-pointer -fno-sanitize-recover=all)
    target_link_options(${tgt} PRIVATE -fsanitize=${_san})
  endif()
endfunction()
within_net_sanitize(within_net)

if(WITHIN_NET_TESTS)
  if(PROJECT_IS_TOP_LEVEL)
    enable_testing()
  endif()
  foreach(t net_unit_test server_test)
    add_executable(within_${t} tests/${t}.cpp)
    target_link_libraries(within_${t} PRIVATE within_net)
    target_compile_options(within_${t} PRIVATE -Wall -Wextra)
    within_net_sanitize(within_${t})
  endforeach()
  add_test(NAME within_net_unit COMMAND within_net_unit_test)
  add_test(NAME within_net_server COMMAND within_server_test)

endif()

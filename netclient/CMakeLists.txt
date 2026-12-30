# within/netclient -- the network behind world.Export. The engine libraries see only vm/netengine.h, which this library
# implements without linking within_vm.
add_library(within_netclient STATIC netclient.cpp)
target_include_directories(within_netclient PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
find_package(Threads REQUIRED)
target_link_libraries(within_netclient PUBLIC Threads::Threads)
add_library(within::netclient ALIAS within_netclient)

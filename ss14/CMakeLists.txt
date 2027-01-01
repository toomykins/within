# within/ss14 -- the bridge for players of the Space Station 14 launcher. Only its keeper is built here, for within_d; the
# bridge itself is a program of its own, which build.sh makes.
add_library(within_ss14 STATIC keeper.cpp)
target_include_directories(within_ss14 PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
add_library(within::ss14 ALIAS within_ss14)

if(BUILD_TESTING)
  # The keeper with a stand-in for the bridge's program: the test itself.
  add_executable(within_keeper_test tests/keeper_test.cpp)
  target_link_libraries(within_keeper_test PRIVATE within_ss14)
  add_test(NAME within_keeper_test COMMAND within_keeper_test)
  set_tests_properties(within_keeper_test PROPERTIES TIMEOUT 120)
endif()

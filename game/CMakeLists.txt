# within/game -- the tick loop, the world-init burst, sessions and the view diff.
add_library(within_game STATIC game.cpp init.cpp session.cpp overlay.cpp input.cpp view.cpp wire.cpp fx.cpp media.cpp ui.cpp clienttext.cpp anim.cpp chains.cpp verbargs.cpp vis.cpp stat.cpp clientverbs.cpp sigcache.cpp topic.cpp upload.cpp transfer.cpp bundle.cpp gzip.cpp memberpages.cpp)
target_include_directories(within_game PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(within_game PUBLIC within_vm within_net within_proto)
add_library(within::game ALIAS within_game)

if(BUILD_TESTING)
  add_executable(within_clienttext_test tests/clienttext_test.cpp)
  target_link_libraries(within_clienttext_test PRIVATE within_game)
  target_include_directories(within_clienttext_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/..)
  add_test(NAME within_clienttext_test COMMAND within_clienttext_test)

  # Starts within_d on a small world and joins it over loopback.
  add_executable(within_join_test tests/join_test.cpp)
  target_link_libraries(within_join_test PRIVATE within_net)
  target_include_directories(within_join_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/..)
  add_test(NAME within_join_test COMMAND within_join_test $<TARGET_FILE:within_d> ${CMAKE_CURRENT_SOURCE_DIR}/tests/data/hello.dmb)
  set_tests_properties(within_join_test PROPERTIES TIMEOUT 60)

  # Who may say who a player is.
  add_executable(within_link_test tests/link_test.cpp)
  target_link_libraries(within_link_test PRIVATE within_net)
  target_include_directories(within_link_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/..)
  add_test(NAME within_link_test COMMAND within_link_test $<TARGET_FILE:within_d> ${CMAKE_CURRENT_SOURCE_DIR}/tests/data/linked.dmb)
  set_tests_properties(within_link_test PROPERTIES TIMEOUT 120)

  # Which players with an account the hub is asked about. The test never answers the challenge, so nothing leaves the machine.
  add_executable(within_accounts_test tests/accounts_test.cpp)
  target_link_libraries(within_accounts_test PRIVATE within_net)
  target_include_directories(within_accounts_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/..)
  add_test(NAME within_accounts_test COMMAND within_accounts_test $<TARGET_FILE:within_d> ${CMAKE_CURRENT_SOURCE_DIR}/tests/data/hello.dmb)
  set_tests_properties(within_accounts_test PROPERTIES TIMEOUT 60)

  add_executable(within_memberpages_test tests/memberpages_test.cpp)
  target_link_libraries(within_memberpages_test PRIVATE within_game)
  target_include_directories(within_memberpages_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/..)
  add_test(NAME within_memberpages_test COMMAND within_memberpages_test)

  # The command lines the programs take and refuse.
  add_executable(within_options_test tests/options_test.cpp)
  target_include_directories(within_options_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/..)
  add_test(NAME within_options_test COMMAND within_options_test $<TARGET_FILE:within_d> $<TARGET_FILE:within_vmrun> ${CMAKE_CURRENT_SOURCE_DIR}/tests/data)
  set_tests_properties(within_options_test PROPERTIES TIMEOUT 120)

endif()

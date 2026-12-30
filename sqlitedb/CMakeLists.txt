# within/sqlitedb -- the SQLite behind /database. The only place libsqlite3 is linked: the engine libraries see
# nothing but the SqlEngine interface in vm/sqlengine.h, which this library implements without linking within_vm.
find_package(SQLite3)
if(NOT SQLite3_FOUND)
  message(STATUS "within/sqlitedb: skipped, libsqlite3 is not installed")
  return()
endif()

add_library(within_sqlitedb STATIC sqlitedb.cpp)
target_include_directories(within_sqlitedb PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_link_libraries(within_sqlitedb PUBLIC SQLite::SQLite3)
add_library(within::sqlitedb ALIAS within_sqlitedb)
target_include_directories(within_sqlitedb PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

# within_vm is defined after this directory; the test is only built when it exists.
if(BUILD_TESTING AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/../vm/CMakeLists.txt)
  add_executable(within_sqlitedb_test tests/database_test.cpp)
  target_link_libraries(within_sqlitedb_test PRIVATE within_sqlitedb within_vm)
  target_compile_definitions(within_sqlitedb_test PRIVATE WITHIN_SQLITEDB_DATA="${CMAKE_CURRENT_SOURCE_DIR}/tests/data")
  add_test(NAME within_sqlitedb_test COMMAND within_sqlitedb_test)
endif()

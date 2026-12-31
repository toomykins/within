# within/vm -- the interpreter. Builds from within/CMakeLists.txt, after core and dmb.
if(NOT TARGET within_dmb)
  message(STATUS "within/vm: skipped, within_dmb is not present")
  return()
endif()

add_library(within_vm STATIC
  interp.cpp loop.cpp program.cpp stackcheck.cpp values.cpp vars.cpp text.cpp casemap.cpp
  objects.cpp movement.cpp contents.cpp verblist.cpp callee.cpp srcgone.cpp ops_atom.cpp ops_json.cpp ops_core.cpp ops_call.cpp ops_flow.cpp ops_text.cpp ops_list.cpp ops_math.cpp
  ops_std.cpp security.cpp ops_move.cpp png.cpp deflate.cpp icon.cpp gif.cpp builtins_icon.cpp ops_file.cpp ops_jsondec.cpp ops_callext.cpp client.cpp builtins.cpp hash.cpp ops_ui.cpp ops_gradient.cpp savefile.cpp database.cpp memcap.cpp memstats.cpp guard.cpp bigstack.cpp dmregex.cpp regexops.cpp vector.cpp visual.cpp looks.cpp filters.cpp varlist.cpp pixloc.cpp)
target_include_directories(within_vm PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(within_vm PUBLIC within_core within_dmb ${CMAKE_DL_LIBS})
add_library(within::vm ALIAS within_vm)

add_executable(within_vmrun tools/vmrun.cpp)
target_link_libraries(within_vmrun PRIVATE within_vm)
if(TARGET within_sqlitedb)
  target_link_libraries(within_vmrun PRIVATE within_sqlitedb)
  target_compile_definitions(within_vmrun PRIVATE WITHIN_HAVE_SQLITE=1)
endif()
if(TARGET within_netclient)
  target_link_libraries(within_vmrun PRIVATE within_netclient)
  target_compile_definitions(within_vmrun PRIVATE WITHIN_HAVE_NETCLIENT=1)
endif()


if(BUILD_TESTING)
  add_executable(within_vm_test tests/vm_test.cpp)
  target_link_libraries(within_vm_test PRIVATE within_vm)
  target_include_directories(within_vm_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/..)
  target_compile_definitions(within_vm_test PRIVATE
    WITHIN_VM_DATA="${CMAKE_CURRENT_SOURCE_DIR}/tests/data"
    WITHIN_VMRUN="$<TARGET_FILE:within_vmrun>")
  if(TARGET within_netclient)
    target_link_libraries(within_vm_test PRIVATE within_netclient)
    target_compile_definitions(within_vm_test PRIVATE WITHIN_HAVE_NETCLIENT=1)
  endif()
  add_test(NAME within_vm_test COMMAND within_vm_test)

  add_executable(within_ui_host_test tests/ui_host_test.cpp)
  target_link_libraries(within_ui_host_test PRIVATE within_vm)
  target_include_directories(within_ui_host_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/..)
  target_compile_definitions(within_ui_host_test PRIVATE WITHIN_VM_DATA="${CMAKE_CURRENT_SOURCE_DIR}/tests/data/client")
  add_test(NAME within_ui_host_test COMMAND within_ui_host_test)
endif()

# step.cpp drives the scheduler one tick at a time for the game layer.
target_sources(within_vm PRIVATE step.cpp ticktime.cpp profile.cpp)

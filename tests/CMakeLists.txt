find_package(Qt5 5.12 REQUIRED COMPONENTS Test)

function(qds_configure_test_target target)
    target_include_directories(${target} PRIVATE ${CMAKE_SOURCE_DIR}/tests)
    add_dependencies(all-test-targets ${target})
endfunction()

function(qds_add_suite_test name target suite)
    add_test(NAME ${name} COMMAND ${target} --suite=${suite})
endfunction()

add_subdirectory(core)
add_subdirectory(io)
add_subdirectory(app)
add_subdirectory(profile)

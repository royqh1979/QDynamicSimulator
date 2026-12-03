add_executable(test-document
    TestDocument.cpp
)
target_link_libraries(test-document PRIVATE QDS::Core Qt5::Test)
add_test(NAME core-document COMMAND test-document)
add_dependencies(all-test-targets test-document)

add_executable(test-simulation-settings
    TestSimulationSettings.cpp
)
target_link_libraries(test-simulation-settings PRIVATE QDS::Core Qt5::Test)
add_test(NAME core-simulation-settings COMMAND test-simulation-settings)
add_dependencies(all-test-targets test-simulation-settings)

add_executable(test-simulation
    TestSimulation.cpp
)
target_link_libraries(test-simulation PRIVATE QDS::Core Qt5::Test)
add_test(NAME core-simulation COMMAND test-simulation)
add_dependencies(all-test-targets test-simulation)

add_executable(test-data-compiler
    TestDataCompiler.cpp
)
target_link_libraries(test-data-compiler PRIVATE QDS::Core Qt5::Test)
add_test(NAME core-data-compiler COMMAND test-data-compiler)
add_dependencies(all-test-targets test-data-compiler)

add_executable(test-simultaneous
    TestSimultaneous.cpp
)
target_link_libraries(test-simultaneous PRIVATE QDS::IO Qt5::Test)
add_test(NAME core-simultaneous COMMAND test-simultaneous)
add_dependencies(all-test-targets test-simultaneous)

add_executable(test-find-zero
    TestFindZero.cpp
)
target_link_libraries(test-find-zero PRIVATE QDS::IO Qt5::Test)
add_test(NAME core-find-zero COMMAND test-find-zero)
add_dependencies(all-test-targets test-find-zero)

add_executable(test-depreciation
    TestDepreciation.cpp
)
target_link_libraries(test-depreciation PRIVATE QDS::IO Qt5::Test)
add_test(NAME core-depreciation COMMAND test-depreciation)
add_dependencies(all-test-targets test-depreciation)

add_executable(test-irr
    TestIrr.cpp
)
target_link_libraries(test-irr PRIVATE QDS::IO Qt5::Test)
add_test(NAME core-irr COMMAND test-irr)
add_dependencies(all-test-targets test-irr)

add_executable(test-data-queries
    TestDataQueries.cpp
)
target_link_libraries(test-data-queries PRIVATE QDS::Core Qt5::Test)
add_test(NAME core-data-queries COMMAND test-data-queries)
add_dependencies(all-test-targets test-data-queries)

add_executable(test-dependency-analysis
    TestDependencyAnalysis.cpp
)
target_include_directories(test-dependency-analysis PRIVATE ${CMAKE_SOURCE_DIR}/src/core/src)
target_link_libraries(test-dependency-analysis PRIVATE QDS::Core Qt5::Test)
add_test(NAME core-dependency-analysis COMMAND test-dependency-analysis)
add_dependencies(all-test-targets test-dependency-analysis)

add_executable(test-queue-state
    TestQueueState.cpp
)
target_link_libraries(test-queue-state PRIVATE QDS::IO Qt5::Test)
add_test(NAME core-queue-state COMMAND test-queue-state)
add_dependencies(all-test-targets test-queue-state)

add_executable(test-conveyor
    TestConveyor.cpp
)
target_link_libraries(test-conveyor PRIVATE QDS::IO Qt5::Test)
add_test(NAME core-conveyor COMMAND test-conveyor)
add_dependencies(all-test-targets test-conveyor)

add_executable(test-delay-batch
    TestDelayBatch.cpp
)
target_link_libraries(test-delay-batch PRIVATE QDS::IO Qt5::Test)
add_test(NAME core-delay-batch COMMAND test-delay-batch)
add_dependencies(all-test-targets test-delay-batch)

add_executable(test-array-shift
    TestArrayShift.cpp
)
target_link_libraries(test-array-shift PRIVATE QDS::IO Qt5::Test)
add_test(NAME core-array-shift COMMAND test-array-shift)
add_dependencies(all-test-targets test-array-shift)

add_executable(test-formula
    TestFormula.cpp
)
target_link_libraries(test-formula PRIVATE QDS::Core Qt5::Test)
add_test(NAME core-formula COMMAND test-formula)
add_dependencies(all-test-targets test-formula)

add_executable(test-analysis
    TestAnalysis.cpp
)
target_link_libraries(test-analysis PRIVATE QDS::Core Qt5::Test)
add_test(NAME core-analysis COMMAND test-analysis)
add_dependencies(all-test-targets test-analysis)

add_executable(test-evaluation
    TestEvaluation.cpp
)
target_link_libraries(test-evaluation PRIVATE QDS::Core Qt5::Test)
add_test(NAME core-evaluation COMMAND test-evaluation)
add_dependencies(all-test-targets test-evaluation)

add_executable(test-arrays
    TestArrays.cpp
)
target_link_libraries(test-arrays PRIVATE QDS::Core Qt5::Test)
add_test(NAME core-arrays COMMAND test-arrays)
add_dependencies(all-test-targets test-arrays)

add_executable(test-array-evaluation
    TestArrayEvaluation.cpp
)
target_link_libraries(test-array-evaluation PRIVATE QDS::Core Qt5::Test)
add_test(NAME core-array-evaluation COMMAND test-array-evaluation)
add_dependencies(all-test-targets test-array-evaluation)

add_executable(test-macros
    TestMacros.cpp
)
target_link_libraries(test-macros PRIVATE QDS::Core Qt5::Test)
add_test(NAME core-macros COMMAND test-macros)
add_dependencies(all-test-targets test-macros)

add_executable(test-macro-expansion
    TestMacroExpansion.cpp
)
target_link_libraries(test-macro-expansion PRIVATE QDS::Core Qt5::Test)
add_test(NAME core-macro-expansion COMMAND test-macro-expansion)
add_dependencies(all-test-targets test-macro-expansion)

add_executable(test-core
    TestCoreMain.cpp
    TestDocument.cpp
    TestArrays.cpp
)
target_link_libraries(test-core PRIVATE QDS::Core Qt5::Test)
qds_configure_test_target(test-core)
qds_add_suite_test(core-document test-core TestDocument)
qds_add_suite_test(core-arrays test-core TestArrays)

add_executable(test-formula
    TestFormulaMain.cpp
    TestFormula.cpp
    TestAnalysis.cpp
    TestEvaluation.cpp
    TestArrayEvaluation.cpp
    TestMacros.cpp
    TestMacroExpansion.cpp
    TestDependencyAnalysis.cpp
)
target_include_directories(test-formula PRIVATE ${CMAKE_SOURCE_DIR}/src/core/src)
target_link_libraries(test-formula PRIVATE QDS::Core Qt5::Test)
qds_configure_test_target(test-formula)
qds_add_suite_test(core-formula test-formula TestFormula)
qds_add_suite_test(core-analysis test-formula TestAnalysis)
qds_add_suite_test(core-evaluation test-formula TestEvaluation)
qds_add_suite_test(core-array-evaluation test-formula TestArrayEvaluation)
qds_add_suite_test(core-macros test-formula TestMacros)
qds_add_suite_test(core-macro-expansion test-formula TestMacroExpansion)
qds_add_suite_test(core-dependency-analysis test-formula TestDependencyAnalysis)

add_executable(test-simulation
    TestSimulationMain.cpp
    TestSimulationSettings.cpp
    TestSimulation.cpp
    TestDataCompiler.cpp
    TestDataQueries.cpp
)
target_link_libraries(test-simulation PRIVATE QDS::Core Qt5::Test)
qds_configure_test_target(test-simulation)
qds_add_suite_test(core-simulation-settings test-simulation TestSimulationSettings)
qds_add_suite_test(core-simulation test-simulation TestSimulation)
qds_add_suite_test(core-data-compiler test-simulation TestDataCompiler)
qds_add_suite_test(core-data-queries test-simulation TestDataQueries)

add_executable(test-state-functions
    TestStateFunctionsMain.cpp
    TestSimultaneous.cpp
    TestFindZero.cpp
    TestDepreciation.cpp
    TestIrr.cpp
    TestQueueState.cpp
    TestConveyor.cpp
    TestDelayBatch.cpp
    TestArrayShift.cpp
)
target_link_libraries(test-state-functions PRIVATE QDS::IO Qt5::Test)
qds_configure_test_target(test-state-functions)
qds_add_suite_test(core-simultaneous test-state-functions TestSimultaneous)
qds_add_suite_test(core-find-zero test-state-functions TestFindZero)
qds_add_suite_test(core-depreciation test-state-functions TestDepreciation)
qds_add_suite_test(core-irr test-state-functions TestIrr)
qds_add_suite_test(core-queue-state test-state-functions TestQueueState)
qds_add_suite_test(core-conveyor test-state-functions TestConveyor)
qds_add_suite_test(core-delay-batch test-state-functions TestDelayBatch)
qds_add_suite_test(core-array-shift test-state-functions TestArrayShift)

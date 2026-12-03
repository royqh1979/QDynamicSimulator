find_package(Qt5 5.12 QUIET COMPONENTS Zlib)

add_executable(test-xmile
    TestXmileFile.cpp
)
target_link_libraries(test-xmile PRIVATE QDS::IO Qt5::Test)
target_compile_definitions(test-xmile PRIVATE
    QDS_SIR_XMILE_PATH="${CMAKE_SOURCE_DIR}/3rdparty/test-models/samples/SIR/SIR.xmile"
    QDS_SIR_RECIPROCAL_XMILE_PATH="${CMAKE_SOURCE_DIR}/3rdparty/test-models/samples/SIR/SIR_reciprocal-dt.xmile"
)
if(TARGET Qt5::Zlib)
    target_link_libraries(test-xmile PRIVATE Qt5::Zlib)
else()
    find_package(ZLIB REQUIRED)
    target_link_libraries(test-xmile PRIVATE ZLIB::ZLIB)
endif()
add_test(NAME io-xmile COMMAND test-xmile)
add_dependencies(all-test-targets test-xmile)

add_executable(test-mdl
    TestMdlFile.cpp
)
target_link_libraries(test-mdl PRIVATE QDS::IO Qt5::Test)
target_compile_definitions(test-mdl PRIVATE
    QDS_ABS_MDL_PATH="${CMAKE_SOURCE_DIR}/3rdparty/test-models/tests/abs/test_abs.mdl"
    QDS_TEACUP_MDL_PATH="${CMAKE_SOURCE_DIR}/3rdparty/test-models/samples/teacup/teacup.mdl"
    QDS_MACRO_MDL_PATH="${CMAKE_SOURCE_DIR}/3rdparty/test-models/tests/macro_expression/test_macro_expression.mdl"
    QDS_SPECIAL_MDL_PATH="${CMAKE_SOURCE_DIR}/3rdparty/test-models/tests/special_characters/test_special_variable_names.mdl"
    QDS_ARRAY_1D_MDL_PATH="${CMAKE_SOURCE_DIR}/3rdparty/test-models/tests/subscript_individually_defined_1d_arrays/subscript_individually_defined_1d_arrays.mdl"
    QDS_ARRAY_2D_MDL_PATH="${CMAKE_SOURCE_DIR}/3rdparty/test-models/tests/subscript_2d_arrays/test_subscript_2d_arrays.mdl"
    QDS_WFINV_MDL_PATH="${CMAKE_SOURCE_DIR}/tests/data/wfinv.mdl"
    QDS_GET_DATA_QUERIES_MDL_PATH="${CMAKE_SOURCE_DIR}/tests/data/get-data-queries.mdl"
)
add_test(NAME io-mdl COMMAND test-mdl)
add_dependencies(all-test-targets test-mdl)

add_executable(test-external-data
    TestExternalData.cpp
)
target_link_libraries(test-external-data PRIVATE QDS::IO Qt5::Test)
add_test(NAME io-external-data COMMAND test-external-data)
add_dependencies(all-test-targets test-external-data)

add_executable(test-dat-file
    TestDatFile.cpp
)
target_link_libraries(test-dat-file PRIVATE QDS::IO Qt5::Test)
add_test(NAME io-dat-file COMMAND test-dat-file)
add_dependencies(all-test-targets test-dat-file)

add_executable(test-array-files
    TestArrayFiles.cpp
)
target_link_libraries(test-array-files PRIVATE QDS::IO Qt5::Test)
target_compile_definitions(test-array-files PRIVATE
    QDS_ARRAY_APPLY_XMILE_PATH="${CMAKE_SOURCE_DIR}/3rdparty/test-models/tests/min_max_1arg/test_min_max_1arg.xmile"
    QDS_ARRAY_INDIVIDUAL_XMILE_PATH="${CMAKE_SOURCE_DIR}/3rdparty/test-models/tests/subscript_individually_defined_1d_arrays/subscript_individually_defined_1d_arrays.xmile"
)
add_test(NAME io-array-files COMMAND test-array-files)
add_dependencies(all-test-targets test-array-files)

add_executable(test-macro-files
    TestMacroFiles.cpp
)
target_link_libraries(test-macro-files PRIVATE QDS::IO Qt5::Test)
add_test(NAME io-macro-files COMMAND test-macro-files)
add_dependencies(all-test-targets test-macro-files)

add_executable(test-simulation-results
    TestSimulationResults.cpp
)
target_link_libraries(test-simulation-results PRIVATE QDS::IO Qt5::Test)
target_compile_definitions(test-simulation-results PRIVATE
    QDS_ABS_XMILE_PATH="${CMAKE_SOURCE_DIR}/3rdparty/test-models/tests/abs/test_abs.xmile"
    QDS_ABS_OUTPUT_PATH="${CMAKE_SOURCE_DIR}/3rdparty/test-models/tests/abs/output.csv"
    QDS_EVAL_ORDER_XMILE_PATH="${CMAKE_SOURCE_DIR}/3rdparty/test-models/tests/eval_order/eval_order.xmile"
    QDS_EVAL_ORDER_OUTPUT_PATH="${CMAKE_SOURCE_DIR}/3rdparty/test-models/tests/eval_order/output.csv"
    QDS_TEACUP_XMILE_PATH="${CMAKE_SOURCE_DIR}/3rdparty/test-models/samples/teacup/teacup.xmile"
    QDS_TEACUP_OUTPUT_PATH="${CMAKE_SOURCE_DIR}/3rdparty/test-models/samples/teacup/output.csv"
    QDS_CHAINED_INIT_XMILE_PATH="${CMAKE_SOURCE_DIR}/3rdparty/test-models/tests/chained_initialization/test_chained_initialization.xmile"
    QDS_CHAINED_INIT_OUTPUT_PATH="${CMAKE_SOURCE_DIR}/3rdparty/test-models/tests/chained_initialization/output.tab"
    QDS_SIR_MODEL_XMILE_PATH="${CMAKE_SOURCE_DIR}/3rdparty/test-models/samples/SIR/SIR.xmile"
    QDS_SIR_MODEL_OUTPUT_PATH="${CMAKE_SOURCE_DIR}/3rdparty/test-models/samples/SIR/output.csv"
    QDS_LOOKUP_XMILE_PATH="${CMAKE_SOURCE_DIR}/3rdparty/test-models/tests/lookups/test_lookups.xmile"
    QDS_LOOKUP_OUTPUT_PATH="${CMAKE_SOURCE_DIR}/3rdparty/test-models/tests/lookups/output.tab"
    QDS_LOOKUP_XSCALE_XMILE_PATH="${CMAKE_SOURCE_DIR}/3rdparty/test-models/tests/lookups/test_lookups_xscale.xmile"
    QDS_INLINE_LOOKUP_XMILE_PATH="${CMAKE_SOURCE_DIR}/3rdparty/test-models/tests/lookups_inline/test_lookups_inline.xmile"
    QDS_INLINE_LOOKUP_OUTPUT_PATH="${CMAKE_SOURCE_DIR}/3rdparty/test-models/tests/lookups_inline/output.tab"
    QDS_TIME_INPUT_MDL_PATH="${CMAKE_SOURCE_DIR}/3rdparty/test-models/tests/input_functions/test_inputs.mdl"
    QDS_TIME_INPUT_OUTPUT_PATH="${CMAKE_SOURCE_DIR}/3rdparty/test-models/tests/input_functions/output.csv"
    QDS_NA_MDL_PATH="${CMAKE_SOURCE_DIR}/3rdparty/test-models/tests/na/test_na.mdl"
    QDS_NA_OUTPUT_PATH="${CMAKE_SOURCE_DIR}/3rdparty/test-models/tests/na/output.tab"
    QDS_XMILE_PULSE_MODEL_PATH="${CMAKE_SOURCE_DIR}/tests/data/xmile-pulse.xmile"
    QDS_XMILE_PULSE_OUTPUT_PATH="${CMAKE_SOURCE_DIR}/tests/data/xmile-pulse-output.csv"
    QDS_HYPERBOLIC_MDL_PATH="${CMAKE_SOURCE_DIR}/tests/data/hyperbolic.mdl"
    QDS_HYPERBOLIC_OUTPUT_PATH="${CMAKE_SOURCE_DIR}/tests/data/hyperbolic-output.csv"
    QDS_GAMMA_LN_MDL_PATH="${CMAKE_SOURCE_DIR}/tests/data/gamma-ln.mdl"
    QDS_GAMMA_LN_OUTPUT_PATH="${CMAKE_SOURCE_DIR}/tests/data/gamma-ln-output.csv"
    QDS_INTEGER_QUANTUM_MDL_PATH="${CMAKE_SOURCE_DIR}/tests/data/integer-quantum.mdl"
    QDS_INTEGER_QUANTUM_OUTPUT_PATH="${CMAKE_SOURCE_DIR}/tests/data/integer-quantum-output.csv"
    QDS_POWER_MDL_PATH="${CMAKE_SOURCE_DIR}/3rdparty/test-models/tests/power/power.mdl"
    QDS_POWER_OUTPUT_PATH="${CMAKE_SOURCE_DIR}/3rdparty/test-models/tests/power/output.tab"
    QDS_ROUNDING_MDL_PATH="${CMAKE_SOURCE_DIR}/3rdparty/test-models/tests/rounding/test_rounding.mdl"
    QDS_ROUNDING_OUTPUT_PATH="${CMAKE_SOURCE_DIR}/3rdparty/test-models/tests/rounding/output.tab"
    QDS_SUBSCRIPTED_ROUND_MDL_PATH="${CMAKE_SOURCE_DIR}/3rdparty/test-models/tests/subscripted_round/test_subscripted_round.mdl"
    QDS_SUBSCRIPTED_ROUND_OUTPUT_PATH="${CMAKE_SOURCE_DIR}/3rdparty/test-models/tests/subscripted_round/output.tab"
    QDS_ARRAY_AGGREGATION_MDL_PATH="${CMAKE_SOURCE_DIR}/tests/data/array-aggregation.mdl"
    QDS_ARRAY_AGGREGATION_OUTPUT_PATH="${CMAKE_SOURCE_DIR}/tests/data/array-aggregation-output.csv"
    QDS_WITH_LOOKUP_MDL_PATH="${CMAKE_SOURCE_DIR}/tests/data/with-lookup.mdl"
    QDS_WITH_LOOKUP_OUTPUT_PATH="${CMAKE_SOURCE_DIR}/tests/data/with-lookup-output.csv"
    QDS_VECTOR_MAP_LOOKUP_MDL_PATH="${CMAKE_SOURCE_DIR}/tests/data/vector-map-lookup.mdl"
    QDS_VECTOR_MAP_LOOKUP_OUTPUT_PATH="${CMAKE_SOURCE_DIR}/tests/data/vector-map-lookup-output.csv"
    QDS_VECTOR_SELECT_MDL_PATH="${CMAKE_SOURCE_DIR}/3rdparty/test-models/tests/vector_select/test_vector_select.mdl"
    QDS_VECTOR_SELECT_OUTPUT_PATH="${CMAKE_SOURCE_DIR}/3rdparty/test-models/tests/vector_select/output.tab"
    QDS_VECTOR_ORDER_MDL_PATH="${CMAKE_SOURCE_DIR}/tests/data/vector-order.mdl"
    QDS_VECTOR_ORDER_OUTPUT_PATH="${CMAKE_SOURCE_DIR}/tests/data/vector-order-output.csv"
    QDS_INVERT_MATRIX_MDL_PATH="${CMAKE_SOURCE_DIR}/tests/data/invert-matrix.mdl"
    QDS_INVERT_MATRIX_OUTPUT_PATH="${CMAKE_SOURCE_DIR}/tests/data/invert-matrix-output.csv"
    QDS_ALLOCATE_BY_PRIORITY_MDL_PATH="${CMAKE_SOURCE_DIR}/3rdparty/test-models/tests/allocate_by_priority/test_allocate_by_priority.mdl"
    QDS_ALLOCATE_BY_PRIORITY_OUTPUT_PATH="${CMAKE_SOURCE_DIR}/3rdparty/test-models/tests/allocate_by_priority/output.tab"
    QDS_ALLOCATE_AVAILABLE_MDL_PATH="${CMAKE_SOURCE_DIR}/tests/data/allocate-available.mdl"
    QDS_ALLOCATE_AVAILABLE_OUTPUT_PATH="${CMAKE_SOURCE_DIR}/3rdparty/test-models/tests/allocate_available/output.tab"
    QDS_ALLOC_P_MARKETP_MDL_PATH="${CMAKE_SOURCE_DIR}/tests/data/alloc-p-marketp.mdl"
    QDS_ALLOC_P_MARKETP_OUTPUT_PATH="${CMAKE_SOURCE_DIR}/tests/data/alloc-p-marketp-output.csv"
    QDS_DEMAND_AT_PRICE_MDL_PATH="${CMAKE_SOURCE_DIR}/tests/data/demand-at-price.mdl"
    QDS_DEMAND_AT_PRICE_OUTPUT_PATH="${CMAKE_SOURCE_DIR}/tests/data/demand-at-price-output.csv"
    QDS_ACTIVE_INITIAL_MDL_PATH="${CMAKE_SOURCE_DIR}/3rdparty/test-models/tests/active_initial/test_active_initial.mdl"
    QDS_ACTIVE_INITIAL_OUTPUT_PATH="${CMAKE_SOURCE_DIR}/3rdparty/test-models/tests/active_initial/output.tab"
    QDS_ACTIVE_INITIAL_CIRCULAR_MDL_PATH="${CMAKE_SOURCE_DIR}/3rdparty/test-models/tests/active_initial_circular/test_active_initial_circular.mdl"
    QDS_ACTIVE_INITIAL_CIRCULAR_OUTPUT_PATH="${CMAKE_SOURCE_DIR}/3rdparty/test-models/tests/active_initial_circular/output.tab"
    QDS_DELAYS_MDL_PATH="${CMAKE_SOURCE_DIR}/3rdparty/test-models/tests/delays/test_delays.mdl"
    QDS_DELAYS_OUTPUT_PATH="${CMAKE_SOURCE_DIR}/3rdparty/test-models/tests/delays/output.tab"
    QDS_SMOOTH_MDL_PATH="${CMAKE_SOURCE_DIR}/3rdparty/test-models/tests/smooth/test_smooth.mdl"
    QDS_SMOOTH_OUTPUT_PATH="${CMAKE_SOURCE_DIR}/3rdparty/test-models/tests/smooth/output.tab"
    QDS_DELAY_XMILE_PATH="${CMAKE_SOURCE_DIR}/3rdparty/test-models/tests/delay_xmile/test_delay_xmile.xmile"
    QDS_DELAY_XMILE_OUTPUT_PATH="${CMAKE_SOURCE_DIR}/3rdparty/test-models/tests/delay_xmile/output.tab"
    QDS_SAFE_DIVISION_MDL_PATH="${CMAKE_SOURCE_DIR}/tests/data/safe-division.mdl"
    QDS_SAFE_DIVISION_OUTPUT_PATH="${CMAKE_SOURCE_DIR}/tests/data/safe-division-output.csv"
    QDS_INITIAL_FUNCTION_MDL_PATH="${CMAKE_SOURCE_DIR}/tests/data/initial-function.mdl"
    QDS_INITIAL_FUNCTION_OUTPUT_PATH="${CMAKE_SOURCE_DIR}/tests/data/initial-function-output.csv"
    QDS_SAMPLE_IF_TRUE_MDL_PATH="${CMAKE_SOURCE_DIR}/3rdparty/test-models/tests/sample_if_true/test_sample_if_true.mdl"
    QDS_SAMPLE_IF_TRUE_OUTPUT_PATH="${CMAKE_SOURCE_DIR}/tests/data/sample-if-true-output.csv"
    QDS_SAMPLE_IF_TRUE_SCALAR_MDL_PATH="${CMAKE_SOURCE_DIR}/tests/data/sample-if-true-scalar.mdl"
    QDS_SAMPLE_IF_TRUE_SCALAR_OUTPUT_PATH="${CMAKE_SOURCE_DIR}/tests/data/sample-if-true-scalar-output.csv"
    QDS_PREVIOUS_REINITIAL_MDL_PATH="${CMAKE_SOURCE_DIR}/tests/data/previous-reinitial.mdl"
    QDS_PREVIOUS_REINITIAL_OUTPUT_PATH="${CMAKE_SOURCE_DIR}/tests/data/previous-reinitial-output.csv"
    QDS_INTEGRATED_STATE_MDL_PATH="${CMAKE_SOURCE_DIR}/tests/data/integrated-state.mdl"
    QDS_INTEGRATED_STATE_OUTPUT_PATH="${CMAKE_SOURCE_DIR}/tests/data/integrated-state-output.csv"
    QDS_TREND_MDL_PATH="${CMAKE_SOURCE_DIR}/3rdparty/test-models/tests/trend/test_trend.mdl"
    QDS_TREND_OUTPUT_PATH="${CMAKE_SOURCE_DIR}/3rdparty/test-models/tests/trend/output.csv"
    QDS_SUBSCRIPTED_TREND_MDL_PATH="${CMAKE_SOURCE_DIR}/3rdparty/test-models/tests/subscripted_trend/test_subscripted_trend.mdl"
    QDS_SUBSCRIPTED_TREND_OUTPUT_PATH="${CMAKE_SOURCE_DIR}/3rdparty/test-models/tests/subscripted_trend/output.tab"
    QDS_DELAY_FIXED_MDL_PATH="${CMAKE_SOURCE_DIR}/3rdparty/test-models/tests/delay_fixed/test_delay_fixed.mdl"
    QDS_DELAY_FIXED_OUTPUT_PATH="${CMAKE_SOURCE_DIR}/3rdparty/test-models/tests/delay_fixed/output.tab"
    QDS_PIPELINE_MDL_PATH="${CMAKE_SOURCE_DIR}/3rdparty/test-models/tests/delay_pipeline/test_pipeline_delays.mdl"
    QDS_PIPELINE_OUTPUT_PATH="${CMAKE_SOURCE_DIR}/3rdparty/test-models/tests/delay_pipeline/output.tab"
    QDS_MACRO_OUTPUTS_MDL_PATH="${CMAKE_SOURCE_DIR}/tests/data/macro-outputs.mdl"
    QDS_MACRO_OUTPUTS_OUTPUT_PATH="${CMAKE_SOURCE_DIR}/tests/data/macro-outputs-output.csv"
    QDS_STATIC_MACRO_STATES_MDL_PATH="${CMAKE_SOURCE_DIR}/tests/data/static-macro-states.mdl"
    QDS_STATIC_MACRO_STATES_OUTPUT_PATH="${CMAKE_SOURCE_DIR}/tests/data/static-macro-states-output.csv"
)
add_test(NAME io-simulation-results COMMAND test-simulation-results)
add_dependencies(all-test-targets test-simulation-results)

if(QDS_ENABLE_XMILE_CORPUS_TESTS)
    add_executable(test-xmile-corpus TestXmileCorpus.cpp)
    target_link_libraries(test-xmile-corpus PRIVATE QDS::IO Qt5::Test)
    target_compile_definitions(test-xmile-corpus PRIVATE QDS_XMILE_CORPUS_DIR="${CMAKE_SOURCE_DIR}/3rdparty/test-models")
    add_test(NAME io-xmile-corpus COMMAND test-xmile-corpus)
    add_dependencies(all-test-targets test-xmile-corpus)
endif()

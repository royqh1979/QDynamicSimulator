add_executable(profile-core
    CoreProfile.cpp
)
target_link_libraries(profile-core PRIVATE QDS::Core Qt5::Core)
add_dependencies(all-profile-targets profile-core)

add_executable(profile-formula
    FormulaProfile.cpp
)
target_link_libraries(profile-formula PRIVATE QDS::Core Qt5::Core)
add_dependencies(all-profile-targets profile-formula)

add_executable(profile-simulation
    SimulationProfile.cpp
)
target_link_libraries(profile-simulation PRIVATE QDS::IO Qt5::Core)
add_dependencies(all-profile-targets profile-simulation)

add_executable(profile-dependency-analysis
    DependencyAnalysisProfile.cpp
)
target_include_directories(profile-dependency-analysis PRIVATE ${CMAKE_SOURCE_DIR}/src/core/src)
target_link_libraries(profile-dependency-analysis PRIVATE QDS::Core Qt5::Core)
add_dependencies(all-profile-targets profile-dependency-analysis)

add_executable(profile-queue-state
    QueueStateProfile.cpp
)
target_link_libraries(profile-queue-state PRIVATE QDS::Core Qt5::Core)
add_dependencies(all-profile-targets profile-queue-state)

add_executable(profile-conveyor
    ConveyorProfile.cpp
)
target_link_libraries(profile-conveyor PRIVATE QDS::Core Qt5::Core)
add_dependencies(all-profile-targets profile-conveyor)

add_executable(profile-delay-batch
    DelayBatchProfile.cpp
)
target_link_libraries(profile-delay-batch PRIVATE QDS::Core Qt5::Core)
add_dependencies(all-profile-targets profile-delay-batch)

add_executable(profile-array-shift
    ArrayShiftProfile.cpp
)
target_link_libraries(profile-array-shift PRIVATE QDS::Core Qt5::Core)
add_dependencies(all-profile-targets profile-array-shift)

add_executable(profile-simultaneous
    SimultaneousProfile.cpp
)
target_link_libraries(profile-simultaneous PRIVATE QDS::Core Qt5::Core)
add_dependencies(all-profile-targets profile-simultaneous)

add_executable(profile-find-zero
    FindZeroProfile.cpp
)
target_link_libraries(profile-find-zero PRIVATE QDS::Core Qt5::Core)
add_dependencies(all-profile-targets profile-find-zero)

add_executable(profile-depreciation
    DepreciationProfile.cpp
)
target_link_libraries(profile-depreciation PRIVATE QDS::Core Qt5::Core)
add_dependencies(all-profile-targets profile-depreciation)

add_executable(profile-irr
    IrrProfile.cpp
)
target_link_libraries(profile-irr PRIVATE QDS::Core Qt5::Core)
add_dependencies(all-profile-targets profile-irr)

add_executable(profile-output-parameters
    OutputParameterProfile.cpp
)
target_link_libraries(profile-output-parameters PRIVATE QDS::Core Qt5::Core)
add_dependencies(all-profile-targets profile-output-parameters)

add_executable(profile-lookup-state
    LookupStateProfile.cpp
)
target_link_libraries(profile-lookup-state PRIVATE QDS::Core Qt5::Core)
add_dependencies(all-profile-targets profile-lookup-state)

add_executable(profile-delay
    DelayProfile.cpp
)
target_link_libraries(profile-delay PRIVATE QDS::Core Qt5::Core)
add_dependencies(all-profile-targets profile-delay)

add_executable(profile-array
    ArrayProfile.cpp
)
target_link_libraries(profile-array PRIVATE QDS::Core Qt5::Core)
add_dependencies(all-profile-targets profile-array)

add_executable(profile-array-operations
    ArrayOperationProfile.cpp
)
target_link_libraries(profile-array-operations PRIVATE QDS::Core Qt5::Core)
add_dependencies(all-profile-targets profile-array-operations)

add_executable(profile-data
    DataProfile.cpp
)
target_include_directories(profile-data PRIVATE ${CMAKE_SOURCE_DIR}/src/core/src)
target_link_libraries(profile-data PRIVATE QDS::Core Qt5::Core)
add_dependencies(all-profile-targets profile-data)

add_executable(profile-dat
    DatProfile.cpp
)
target_link_libraries(profile-dat PRIVATE QDS::IO Qt5::Core)
add_dependencies(all-profile-targets profile-dat)

add_executable(profile-external-data
    ExternalDataProfile.cpp
)
target_link_libraries(profile-external-data PRIVATE QDS::IO Qt5::Core)
add_dependencies(all-profile-targets profile-external-data)

add_executable(profile-builtins
    BuiltinFunctionProfile.cpp
)
target_link_libraries(profile-builtins PRIVATE QDS::Core Qt5::Core)
add_dependencies(all-profile-targets profile-builtins)

add_executable(profile-safe-division
    SafeDivisionProfile.cpp
)
target_link_libraries(profile-safe-division PRIVATE QDS::Core Qt5::Core)
add_dependencies(all-profile-targets profile-safe-division)

add_executable(profile-integrated-state
    IntegratedStateProfile.cpp
)
target_link_libraries(profile-integrated-state PRIVATE QDS::Core Qt5::Core)
add_dependencies(all-profile-targets profile-integrated-state)

add_executable(random-samples
    RandomSamples.cpp
)
target_link_libraries(random-samples PRIVATE QDS::Core Qt5::Core)
add_dependencies(all-profile-targets random-samples)

add_executable(profile-mdl
    MdlProfile.cpp
)
target_link_libraries(profile-mdl PRIVATE QDS::IO Qt5::Core)
target_compile_definitions(profile-mdl PRIVATE
    QDS_ABS_MDL_PATH="${CMAKE_SOURCE_DIR}/3rdparty/test-models/tests/abs/test_abs.mdl"
    QDS_TEACUP_MDL_PATH="${CMAKE_SOURCE_DIR}/3rdparty/test-models/samples/teacup/teacup.mdl"
    QDS_WFINV_MDL_PATH="${CMAKE_SOURCE_DIR}/tests/data/wfinv.mdl"
)
add_dependencies(all-profile-targets profile-mdl)

add_executable(profile-editor
    EditorProfile.cpp
)
target_link_libraries(profile-editor PRIVATE QDS::Editor Qt5::Widgets)
target_compile_definitions(profile-editor PRIVATE QDS_SIR_XMILE_PATH="${CMAKE_SOURCE_DIR}/3rdparty/test-models/samples/SIR/SIR.xmile")
target_compile_definitions(profile-editor PRIVATE QDS_MOVE_UNDO_QDS_PATH="${CMAKE_SOURCE_DIR}/tests/data/move-undo.qds")
add_dependencies(all-profile-targets profile-editor)

add_executable(profile-icons
    IconProfile.cpp
    ../../src/app/resources/icons.qrc
)
target_link_libraries(profile-icons PRIVATE Qt5::Widgets Qt5::Svg)
add_dependencies(all-profile-targets profile-icons)

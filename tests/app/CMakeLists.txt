add_executable(test-app
    TestAppMain.cpp
    TestEditor.cpp
    TestSimulationController.cpp
    TestIcons.cpp
    ../../src/app/resources/icons.qrc
)
target_link_libraries(test-app PRIVATE QDS::Editor Qt5::Test Qt5::Svg)
target_compile_definitions(test-app PRIVATE
    QDS_SIR_XMILE_PATH="${CMAKE_SOURCE_DIR}/3rdparty/test-models/samples/SIR/SIR.xmile"
    QDS_MOVE_UNDO_QDS_PATH="${CMAKE_SOURCE_DIR}/tests/data/move-undo.qds"
    QDS_ZH_CN_TS_PATH="${CMAKE_SOURCE_DIR}/translations/qds_zh_CN.ts"
    QDS_TEACUP_MDL_PATH="${CMAKE_SOURCE_DIR}/3rdparty/test-models/samples/teacup/teacup.mdl"
    QDS_WFINV_MDL_PATH="${CMAKE_SOURCE_DIR}/tests/data/wfinv.mdl"
)
qds_configure_test_target(test-app)
qds_add_suite_test(editor-commands test-app TestEditor)
qds_add_suite_test(editor-simulation-controller test-app TestSimulationController)
qds_add_suite_test(icons-resources test-app TestIcons)

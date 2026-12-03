cmake_minimum_required(VERSION 3.16)

project(ZhiChangSim VERSION 0.1.0 LANGUAGES CXX)

option(QDS_ENABLE_XMILE_CORPUS_TESTS "Validate all SDXorg XMILE models during testing" OFF)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

find_package(Qt5 5.12 REQUIRED COMPONENTS Widgets Svg Charts LinguistTools)

if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/3rdparty/eigen/Eigen/Core")
    message(FATAL_ERROR "Eigen submodule is missing; run git submodule update --init --recursive")
endif()
add_library(qds-eigen INTERFACE)
add_library(Eigen3::Eigen ALIAS qds-eigen)
target_include_directories(qds-eigen INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/3rdparty/eigen")

add_subdirectory(src/core)
add_subdirectory(src/io)
add_subdirectory(src/app)

include(CTest)
if(BUILD_TESTING)
    add_custom_target(all-test-targets)
    add_custom_target(all-profile-targets)
    add_subdirectory(tests)
endif()

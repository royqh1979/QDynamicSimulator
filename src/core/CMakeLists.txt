find_package(Qt5 5.12 REQUIRED COMPONENTS Core)

add_library(qds-core STATIC
    include/core/ArrayStorage.h
    include/core/ChangeSet.h
    include/core/Data.h
    include/core/Diagram.h
    include/core/Dimension.h
    include/core/Document.h
    include/core/Element.h
    include/core/ElementRange.h
    include/core/formula/Allocation.h
    include/core/formula/Analysis.h
    include/core/formula/Binding.h
    include/core/formula/Evaluation.h
    include/core/formula/Formula.h
    include/core/formula/Function.h
    include/core/Identifier.h
    include/core/Lookup.h
    include/core/Macro.h
    include/core/MacroExpansion.h
    include/core/MissingValue.h
    include/core/Model.h
    include/core/SimulationSettings.h
    include/core/simulation/Simulation.h
    include/core/Validation.h
    include/core/Value.h
    src/Data.cpp
    src/DataCompiler.cpp
    src/DataCompiler.h
    src/Diagram.cpp
    src/Dimension.cpp
    src/Document.cpp
    src/ExpandedFormulaOptimizer.cpp
    src/ExpandedFormulaOptimizer.h
    src/formula/Allocation.cpp
    src/formula/Analysis.cpp
    src/formula/Depreciation.cpp
    src/formula/Depreciation.h
    src/formula/Evaluation.cpp
    src/formula/Formula.cpp
    src/formula/Function.cpp
    src/formula/Irr.cpp
    src/formula/Irr.h
    src/Identifier.cpp
    src/Lookup.cpp
    src/Macro.cpp
    src/MacroExpansion.cpp
    src/Model.cpp
    src/SimulationSettings.cpp
    src/simulation/DependencyAnalysis.cpp
    src/simulation/DependencyAnalysis.h
    src/simulation/FindZeroSolver.cpp
    src/simulation/FindZeroSolver.h
    src/simulation/Simulation.cpp
    src/Validation.cpp
)
add_library(QDS::Core ALIAS qds-core)

target_compile_features(qds-core PUBLIC cxx_std_17)

target_include_directories(qds-core
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(qds-core
    PUBLIC Qt5::Core
    PRIVATE Eigen3::Eigen
)

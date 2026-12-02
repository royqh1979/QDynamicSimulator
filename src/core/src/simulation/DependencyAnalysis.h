#pragma once

#include <core/formula/Binding.h>

#include <QHash>
#include <QSet>

#include <unordered_map>

namespace qds::core {

using SimulationDependencyMap = QHash<EntityId, QSet<EntityId>>;

struct SimulationDependencyAnalysis {
    SimulationDependencyMap initialization;
    SimulationDependencyMap evaluation;
    SimulationDependencyMap rate;
    SimulationDependencyMap commit;
    SimulationDependencyMap scheduling;
    SimulationDependencyMap runtime;
};

struct SimulationBindingView {
    const std::unordered_map<EntityId, CompiledElementFormula> *formulas = nullptr;
    const QHash<EntityId, EntityId> *outputProducers = nullptr;
};

SimulationDependencyAnalysis analyzeSimulationDependencies(const SimulationBindingView &binding);

} // namespace qds::core

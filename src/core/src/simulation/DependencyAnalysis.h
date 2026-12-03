#pragma once

#include <core/formula/Binding.h>

#include <QHash>
#include <QSet>

#include <unordered_map>

namespace qds::core {

using SimulationDependencyMap = QHash<EntityId, QSet<EntityId>>;

struct DelaySamplingAnalysis {
    EntityId owner = 0;
    const BoundCallNode *call = nullptr;
    std::size_t state = 0;
    QSet<EntityId> dependencies;
    QSet<EntityId> initializationDependencies;
};

struct SimulationDependencyAnalysis {
    SimulationDependencyMap initialization;
    SimulationDependencyMap evaluation;
    SimulationDependencyMap rate;
    SimulationDependencyMap commit;
    SimulationDependencyMap scheduling;
    SimulationDependencyMap exogenous;
    SimulationDependencyMap runtime;
    QVector<DelaySamplingAnalysis> delaySampling;
    QVector<DelaySamplingAnalysis> delayInitialization;
};

struct SimulationBindingView {
    const std::unordered_map<EntityId, CompiledElementFormula> *formulas = nullptr;
    const QHash<EntityId, EntityId> *outputProducers = nullptr;
};

SimulationDependencyAnalysis analyzeSimulationDependencies(const SimulationBindingView &binding);

} // namespace qds::core

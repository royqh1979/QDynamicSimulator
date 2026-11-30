#pragma once

#include <core/Document.h>
#include <core/simulation/Simulation.h>

QVector<qds::core::EntityId> directSimulationCauses(const qds::core::ExpandedModel &model,
    const qds::core::SimulationPlan &plan, qds::core::EntityId dependent);

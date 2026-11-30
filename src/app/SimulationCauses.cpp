#include "SimulationCauses.h"

#include <algorithm>

using namespace qds::core;

QVector<EntityId> directSimulationCauses(const ExpandedModel &model, const SimulationPlan &plan, EntityId dependent)
{
    QSet<EntityId> unique;
    const ExpandedVariable *element = model.find(dependent);
    if (!element)
        return {};
    if (element->kind() == ElementKind::Stock) {
        for (const ExpandedVariable &candidate : model.variables()) {
            if (candidate.kind() != ElementKind::Flow)
                continue;
            const FlowEndpoints endpoints = candidate.flowEndpoints();
            if (endpoints.from == dependent || endpoints.to == dependent)
                unique.insert(candidate.id());
        }
    } else {
        const QVector<EntityId> references = plan.references(dependent);
        unique = QSet<EntityId>(references.begin(), references.end());
    }
    unique.remove(dependent);
    QVector<EntityId> result(unique.begin(), unique.end());
    std::sort(result.begin(), result.end());
    return result;
}

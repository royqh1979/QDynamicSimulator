#pragma once

#include <core/simulation/Simulation.h>

#include <QHash>
#include <QString>
#include <QVector>

#include <functional>

namespace qds::io {

struct ExternalDataLoadContext {
    QString baseDirectory;
    std::function<bool()> cancelled;
};

struct ExternalDataLoadResult {
    QHash<qds::core::EntityId, qds::core::DataSeries> series;
    QVector<qds::core::ModelIssue> issues;
    bool cancelled = false;
    int fileReads = 0;
    int fileParses = 0;
};

ExternalDataLoadResult loadExternalData(const qds::core::Document &document,
    const ExternalDataLoadContext &context = {});

qds::core::SimulationCompileResult compileSimulationWithExternalData(const qds::core::Document &document,
    const ExternalDataLoadContext &context = {}, quint64 compilationRevision = 0);

} // namespace qds::io

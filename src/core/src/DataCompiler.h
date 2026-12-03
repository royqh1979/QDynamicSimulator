#pragma once

#include <core/Document.h>
#include <core/Validation.h>

namespace qds::core {

struct DataCompilationResult {
    QHash<EntityId, DataSeries> series;
    QVector<ModelIssue> issues;
};

DataCompilationResult compileDataSeries(const Document &document);

} // namespace qds::core

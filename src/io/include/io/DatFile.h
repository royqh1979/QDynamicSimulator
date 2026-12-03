#pragma once

#include <io/ExternalData.h>

#include <QHash>
#include <QStringList>
#include <QVector>

namespace qds::io {

struct DatImportResult {
    QHash<QString, qds::core::DataSeries> series;
    QStringList names;
    QVector<qds::core::ModelIssue> issues;
    bool cancelled = false;
    int fileReads = 0;
    int variableBlocks = 0;
};

DatImportResult importDatText(const QString &text, const ExternalDataLoadContext &context = {});
DatImportResult importDatFile(const QString &path, const ExternalDataLoadContext &context = {});

} // namespace qds::io

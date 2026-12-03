#include <io/ExternalData.h>

#include <QElapsedTimer>
#include <QFile>
#include <QTemporaryDir>
#include <QTextStream>

#include <cstdlib>

using namespace qds::core;
using namespace qds::io;

namespace {

struct Metrics {
    qint64 elapsedNs = 0;
    double checksum = 0.0;
    int reads = 0;
    int parses = 0;
};

EntityId addExternal(Document &document, const QString &name)
{
    const EntityId id = document.createVariable(ElementKind::Data);
    document.rename(id, name);
    document.setEquation(id, "GET_DIRECT_DATA('input.csv', '', '1', 'B2')");
    return id;
}

Document makeDocument(int sources)
{
    Document document;
    for (int index = 0; index < sources; ++index)
        addExternal(document, QStringLiteral("input%1").arg(index + 1));
    document.setSimulationSettings({0.0, 63.0, 1.0, 1.0});
    return document;
}

void writeInput(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        std::abort();
    QTextStream out(&file);
    out << "Time";
    for (int index = 0; index < 64; ++index)
        out << ',' << index;
    out << "\nData";
    for (int index = 0; index < 64; ++index)
        out << ',' << index + 1;
    out << "\n";
    if (file.error() != QFileDevice::NoError)
        std::abort();
}

double checksum(const DataSeries &series)
{
    double result = 0.0;
    for (const Value &value : series.values())
        result += std::get<double>(value);
    return result;
}

Metrics profileLoad(const Document &document, int expectedSources, const QString &baseDirectory, int iterations,
    bool cancellationChecks)
{
    Metrics result;
    QElapsedTimer timer;
    timer.start();
    for (int iteration = 0; iteration < iterations; ++iteration) {
        ExternalDataLoadContext context;
        context.baseDirectory = baseDirectory;
        if (cancellationChecks)
            context.cancelled = [] { return false; };
        const ExternalDataLoadResult loaded = loadExternalData(document, context);
        if (loaded.cancelled || !loaded.issues.isEmpty() || loaded.series.size() != expectedSources)
            std::abort();
        result.reads += loaded.fileReads;
        result.parses += loaded.fileParses;
        for (auto it = loaded.series.constBegin(); it != loaded.series.constEnd(); ++it)
            result.checksum += checksum(*it);
    }
    result.elapsedNs = timer.nsecsElapsed();
    return result;
}

void print(const char *name, int iterations, const Metrics &metrics, QTextStream &out)
{
    out << name << ',' << iterations << ','
        << QString::number(metrics.elapsedNs / 1e6, 'f', 6) << ','
        << QString::number(metrics.elapsedNs / double(iterations), 'f', 3) << ','
        << QString::number(metrics.checksum / iterations, 'g', 17) << ','
        << metrics.reads << ',' << metrics.parses << '\n';
}

} // namespace

int main(int argc, char **argv)
{
    const int iterations = argc > 1 ? QString(argv[1]).toInt() : 10000;
    if (iterations <= 0)
        return 2;
    QTemporaryDir directory;
    if (!directory.isValid())
        return 3;
    writeInput(directory.filePath("input.csv"));
    QTextStream out(stdout);
    out << "scenario,iterations,total_ms,ns_per_iteration,checksum,file_reads,file_parses\n";
    const Document single = makeDocument(1);
    print("direct_load", iterations, profileLoad(single, 1, directory.path(), iterations, false), out);
    print("direct_load_cancel_checks", iterations, profileLoad(single, 1, directory.path(), iterations, true), out);
    const Document shared = makeDocument(8);
    print("shared_8_load", iterations, profileLoad(shared, 8, directory.path(), iterations, false), out);

    const SimulationCompileResult compiled = compileSimulationWithExternalData(single, {directory.path(), {}});
    if (!compiled.plan)
        return 4;
    QElapsedTimer timer;
    timer.start();
    double runChecksum = 0.0;
    for (int iteration = 0; iteration < iterations; ++iteration) {
        const SimulationRun run = SimulationRunner(*compiled.plan).run();
        if (run.status() != SimulationRunStatus::Completed || run.series("input1").size() != 64)
            return 5;
        runChecksum += run.series("input1").back();
    }
    Metrics runMetrics;
    runMetrics.elapsedNs = timer.nsecsElapsed();
    runMetrics.checksum = runChecksum;
    print("plan_run", iterations, runMetrics, out);
    return 0;
}

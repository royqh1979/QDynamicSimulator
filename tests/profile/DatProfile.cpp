#include <io/DatFile.h>

#include <QElapsedTimer>
#include <QFile>
#include <QTemporaryDir>
#include <QTextStream>

#include <cstdlib>

using namespace qds::core;
using namespace qds::io;

namespace {

void writeInput(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        std::abort();
    QTextStream out(&file);
    for (int variable = 0; variable < 8; ++variable) {
        for (int block = 0; block < 2; ++block) {
            out << "variable" << variable + 1 << '\n';
            for (int index = 0; index < 32; ++index) {
                const int sample = block * 32 + index;
                out << sample << ' ' << sample + variable + 1.0 << '\n';
            }
        }
    }
    if (file.error() != QFileDevice::NoError)
        std::abort();
}

void profile(const QString &path, int iterations, bool cancellationChecks, QTextStream &out)
{
    QElapsedTimer timer;
    timer.start();
    double checksum = 0.0;
    int reads = 0;
    int blocks = 0;
    for (int iteration = 0; iteration < iterations; ++iteration) {
        ExternalDataLoadContext context;
        if (cancellationChecks)
            context.cancelled = [] { return false; };
        const DatImportResult result = importDatFile(path, context);
        if (result.cancelled || !result.issues.isEmpty() || result.series.size() != 8)
            std::abort();
        reads += result.fileReads;
        blocks += result.variableBlocks;
        for (const QString &name : result.names) {
            for (const Value &value : result.series.value(name).values())
                checksum += std::get<double>(value);
        }
    }
    const qint64 elapsedNs = timer.nsecsElapsed();
    out << (cancellationChecks ? "dat_import_cancel_checks" : "dat_import") << ',' << iterations << ','
        << QString::number(elapsedNs / 1e6, 'f', 6) << ','
        << QString::number(elapsedNs / double(iterations), 'f', 3) << ','
        << QString::number(checksum / iterations, 'g', 17) << ','
        << reads << ',' << blocks << '\n';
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
    const QString path = directory.filePath("input.dat");
    writeInput(path);
    QTextStream out(stdout);
    out << "scenario,iterations,total_ms,ns_per_iteration,checksum,file_reads,variable_blocks\n";
    profile(path, iterations, false, out);
    profile(path, iterations, true, out);
    return 0;
}

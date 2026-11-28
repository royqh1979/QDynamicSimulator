#include <core/Document.h>
#include <core/formula/Evaluation.h>
#include <core/formula/Formula.h>

#include <QElapsedTimer>
#include <QTextStream>

#include <cmath>

using namespace qds::core;

int main(int argc, char **argv)
{
    const int iterations = argc > 1 ? QString(argv[1]).toInt() : 1000000;
    const int arraySize = argc > 2 ? QString(argv[2]).toInt() : 16;
    if (iterations <= 0 || arraySize <= 0)
        return 2;

    Document document;
    document.defineDimension("N", arraySize);
    QVector<double> values(arraySize);
    for (int index = 0; index < arraySize; ++index)
        values[index] = index + 1.0;
    const ArrayValue input {{"N"}, {static_cast<std::size_t>(arraySize)}, values};
    EvaluationContext context;
    context.readDimension = [&document](const QString &name) { return document.findDimension(name); };
    context.readVariable = [&input](const QString &name) -> std::optional<Value> {
        return name == "input" ? std::optional<Value>(input) : std::nullopt;
    };

    const Formula scalarFormula = analyzeFormula("XIDZ(6, 0, 7) + ZIDZ(6, 0) + XIDZ(6, 3, 7) + ZIDZ(6, 3)");
    const Formula arrayFormula = analyzeFormula(
        "XIDZ(input, 0, 7) + ZIDZ(input, 0) + XIDZ(input, 2, 7) + ZIDZ(input, 2)");
    if (!scalarFormula.root() || !arrayFormula.root() || !scalarFormula.issues().isEmpty()
        || !arrayFormula.issues().isEmpty())
        return 3;

    QTextStream out(stdout);
    out << "scenario,iterations,array_size,total_ms,ns_per_iteration,checksum\n";
    for (int scenario = 0; scenario < 2; ++scenario) {
        const Formula &formula = scenario == 0 ? scalarFormula : arrayFormula;
        QElapsedTimer timer;
        timer.start();
        double checksum = 0.0;
        for (int iteration = 0; iteration < iterations; ++iteration) {
            const EvaluationResult result = evaluateFormula(formula.root(), context);
            if (!result.value)
                return 4;
            if (scenario == 0) {
                checksum += std::get<double>(*result.value);
            } else {
                for (const double value : std::get<ArrayValue>(*result.value).values())
                    checksum += value;
            }
        }
        const qint64 elapsedNs = timer.nsecsElapsed();
        const double expected = scenario == 0 ? 11.0 : 7.0 * arraySize + arraySize * (arraySize + 1.0) / 2.0;
        if (std::abs(checksum / iterations - expected) > 1e-9)
            return 5;
        out << (scenario == 0 ? "safe_division_scalar" : "safe_division_array") << ','
            << iterations << ',' << arraySize << ',' << QString::number(elapsedNs / 1e6, 'f', 6) << ','
            << QString::number(elapsedNs / double(iterations), 'f', 3) << ','
            << QString::number(checksum / iterations, 'g', 17) << '\n';
    }
    return 0;
}

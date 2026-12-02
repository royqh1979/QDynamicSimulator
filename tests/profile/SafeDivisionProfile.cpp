#include <core/formula/Evaluation.h>
#include <core/formula/Formula.h>

#include <QElapsedTimer>
#include <QTextStream>

#include <cmath>
#include <cstdlib>

using namespace qds::core;

namespace {

struct Scenario {
    const char *name;
    const char *formula;
    double expected;
};

} // namespace

int main(int argc, char **argv)
{
    const int iterations = argc > 1 ? std::atoi(argv[1]) : 10000;
    if (iterations <= 0)
        return 2;
    const Scenario scenarios[] = {
        {"safe_full", "XIDZ(6, 0, 7) + ZIDZ(6, 0) + XIDZ(6, 3, 7) + ZIDZ(6, 3)", 11.0},
        {"xidz_zero", "XIDZ(6, 0, 7)", 7.0},
        {"zidz_zero", "ZIDZ(6, 0)", 0.0},
        {"xidz_nonzero", "XIDZ(6, 3, 7)", 2.0},
        {"zidz_nonzero", "ZIDZ(6, 3)", 2.0},
        {"division", "6 / 3", 2.0},
        {"binary_add", "1 + 2", 3.0},
        {"literal", "11", 11.0},
    };
    QTextStream out(stdout);
    out << "scenario,iterations,total_ms,ns_per_iteration,checksum\n";
    const EvaluationContext context;
    for (const Scenario &scenario : scenarios) {
        const Formula formula = analyzeFormula(QString::fromLatin1(scenario.formula));
        if (!formula.root() || !formula.issues().isEmpty())
            return 3;
        QElapsedTimer timer;
        timer.start();
        double checksum = 0.0;
        for (int iteration = 0; iteration < iterations; ++iteration) {
            const EvaluationResult result = evaluateFormula(formula.root(), context);
            if (!result.value)
                return 4;
            checksum += std::get<double>(*result.value);
        }
        const qint64 elapsedNs = timer.nsecsElapsed();
        if (std::abs(checksum / iterations - scenario.expected) > 1e-9)
            return 5;
        out << scenario.name << ',' << iterations << ','
            << QString::number(elapsedNs / 1e6, 'f', 6) << ','
            << QString::number(elapsedNs / double(iterations), 'f', 3) << ','
            << QString::number(checksum / iterations, 'g', 17) << '\n';
    }
    return 0;
}

#include <core/Document.h>
#include <core/simulation/Simulation.h>

#include <QTextStream>

using namespace qds::core;

int main(int argc, char **argv)
{
    const int count = argc > 1 ? QString(argv[1]).toInt() : 20000;
    if (count <= 0)
        return 2;
    Document document;
    const auto add = [&document](const QString &name, const QString &equation) {
        const EntityId id = document.createVariable(ElementKind::Variable);
        document.rename(id, name);
        document.setEquation(id, equation);
    };
    const EntityId pdf = document.createLookup();
    document.rename(pdf, "pdf");
    document.setLookup(pdf, LookupDefinition::create({0.0, 1.0, 2.0}, {0.0, 1.0, 0.0}, LookupKind::Continuous));
    add("uniform", "RANDOM(0, 10)");
    add("normal_output", "NORMAL(2, 1)");
    add("lognormal_output", "LOGNORMAL(10, 1)");
    add("poisson_output", "POISSON(3)");
    add("exponential_output", "EXPRND(1)");
    add("zero_one", "RANDOM_01()");
    add("uniform_alias", "RANDOM_UNIFORM(0, 10, 0)");
    add("random_exponential_output", "RANDOM_EXPONENTIAL(0, 100, 0, 1, 0)");
    add("random_gamma_output", "RANDOM_GAMMA(0, 100, 2, 0, 1, 0)");
    add("random_weibull_output", "RANDOM_WEIBULL(0, 100, 2, 0, 1, 0)");
    add("random_normal_output", "RANDOM_NORMAL(-100, 100, 2, 1, 0)");
    add("random_binomial_output", "RANDOM_BINOMIAL(0, 100, 0.3, 10, 0, 1, 0)");
    add("random_negative_output", "RANDOM_NEGATIVE_BINOMIAL(0, 100, 0.3, 4, 0)");
    add("random_poisson_output", "RANDOM_POISSON(0, 100, 3, 0, 1, 0)");
    add("random_beta_output", "RANDOM_BETA(0, 100, 2, 3, 10, 2, 0)");
    add("random_triangular_output", "RANDOM_TRIANGULAR(0, 10, 0, 2, 10, 0)");
    add("random_lookup_output", "RANDOM_LOOKUP(pdf, 0, 2, 0, 1, 0)");
    document.setSimulationSettings({0.0, count - 1.0, 1.0, 1.0});
    const SimulationCompileResult compiled = compileSimulation(document);
    if (!compiled.plan)
        return 3;
    const SimulationRun run = SimulationRunner(*compiled.plan).run();
    if (run.status() != SimulationRunStatus::Completed || run.times().size() != count)
        return 4;

    QTextStream output(stdout);
    output.setRealNumberPrecision(17);
    output << "series,index,value\n";
    RandomStreamState state;
    auto &raw = state.stream(0);
    for (int index = 0; index < 16; ++index)
        output << "raw," << index << ',' << raw() << "\n";
    for (const QString &name : {QStringLiteral("uniform"), QStringLiteral("normal_output"),
             QStringLiteral("lognormal_output"), QStringLiteral("poisson_output"), QStringLiteral("exponential_output"),
             QStringLiteral("zero_one"), QStringLiteral("uniform_alias"), QStringLiteral("random_exponential_output"),
             QStringLiteral("random_gamma_output"), QStringLiteral("random_weibull_output"),
             QStringLiteral("random_normal_output"), QStringLiteral("random_binomial_output"),
             QStringLiteral("random_negative_output"), QStringLiteral("random_poisson_output"),
             QStringLiteral("random_beta_output"), QStringLiteral("random_triangular_output"),
             QStringLiteral("random_lookup_output")}) {
        const QVector<double> series = run.series(name);
        for (int index = 0; index < series.size(); ++index)
            output << name << ',' << index << ',' << series[index] << "\n";
    }
    return 0;
}

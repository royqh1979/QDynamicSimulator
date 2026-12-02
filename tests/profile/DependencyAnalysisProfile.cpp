#include <core/Document.h>
#include <core/formula/Function.h>
#include <core/simulation/Simulation.h>
#include <simulation/DependencyAnalysis.h>

#include <QElapsedTimer>
#include <QTextStream>

using namespace qds::core;

namespace {

std::unique_ptr<FormulaNode> reference(EntityId id)
{
    return std::make_unique<BoundReferenceNode>(ReferenceTargetKind::ModelVariable, QStringLiteral("input"), 0, 0,
        SourceSpan {}, id);
}

std::unique_ptr<FormulaNode> call(const QString &name, std::vector<std::unique_ptr<FormulaNode>> arguments)
{
    return std::make_unique<BuiltinCallNode>(name, *findFunctionSignature(name), std::move(arguments), SourceSpan {});
}

void setFormula(std::unordered_map<EntityId, CompiledElementFormula> &formulas, EntityId owner,
    std::unique_ptr<FormulaNode> root)
{
    CompiledElementFormula compiled;
    compiled.formula = CompiledFormula(std::move(root));
    formulas.emplace(owner, std::move(compiled));
}

quint64 referenceChecksum(const SimulationDependencyAnalysis &analysis)
{
    quint64 checksum = 0;
    for (const SimulationDependencyMap *map : {&analysis.initialization, &analysis.evaluation, &analysis.rate,
             &analysis.commit, &analysis.runtime}) {
        for (auto it = map->constBegin(); it != map->constEnd(); ++it) {
            checksum += static_cast<quint64>(it.key());
            for (EntityId id : it.value())
                checksum += id;
        }
    }
    return checksum;
}

bool compileScenario(const QString &name, const Document &document, int count)
{
    QElapsedTimer timer;
    timer.start();
    quint64 checksum = 0;
    bool split = false;
    for (int index = 0; index < count; ++index) {
        const SimulationCompileResult compiled = compileSimulation(document);
        if (!compiled.plan) {
            QTextStream(stderr) << name << " compilation failed\n";
            return false;
        }
        split = compiled.plan->requiresSplitScheduling();
        checksum += compiled.plan->outputOrder().size();
        for (EntityId id : compiled.plan->outputOrder())
            checksum += compiled.plan->references(id).size();
    }
    const qint64 elapsed = timer.nsecsElapsed();
    QTextStream(stdout) << "compile " << name << " count=" << count << " total_ms=" << elapsed / 1e6
                        << " ns_per_compile=" << elapsed / double(count) << " split=" << split
                        << " checksum=" << checksum << "\n";
    return true;
}

bool analysisScenario(const QString &name, const std::unordered_map<EntityId, CompiledElementFormula> &formulas,
    int count)
{
    const SimulationBindingView binding {&formulas};
    QElapsedTimer timer;
    timer.start();
    quint64 checksum = 0;
    SimulationDependencyAnalysis analysis;
    for (int index = 0; index < count; ++index) {
        analysis = analyzeSimulationDependencies(binding);
        checksum += referenceChecksum(analysis);
    }
    const qint64 elapsed = timer.nsecsElapsed();
    QTextStream(stdout) << "analysis " << name << " count=" << count << " total_ms=" << elapsed / 1e6
                        << " ns_per_analysis=" << elapsed / double(count) << " init=" << analysis.initialization.size()
                        << " evaluation=" << analysis.evaluation.size() << " rate=" << analysis.rate.size()
                        << " commit=" << analysis.commit.size() << " scheduling=" << analysis.scheduling.size()
                        << " runtime=" << analysis.runtime.size() << " delay_init=" << analysis.delayInitialization.size()
                        << " delay_samples=" << analysis.delaySampling.size() << " checksum=" << checksum << "\n";
    return checksum != 0;
}

} // namespace

int main(int argc, char **argv)
{
    const int count = argc > 1 ? QString(argv[1]).toInt() : 10000;
    if (count <= 0)
        return 2;

    Document simple;
    const EntityId simpleOutput = simple.createVariable(ElementKind::Variable);
    simple.setEquation(simpleOutput, "ABS(TIME)");
    Document active;
    const EntityId activeOutput = active.createVariable(ElementKind::Variable);
    active.setEquation(activeOutput, "active_initial(ABS(TIME), 1)");
    Document delay;
    const EntityId delayOutput = delay.createVariable(ElementKind::Variable);
    delay.setEquation(delayOutput, "SMOOTH(TIME, 1)");
    Document initial;
    const EntityId initialOutput = initial.createVariable(ElementKind::Variable);
    initial.rename(initialOutput, "a");
    initial.setEquation(initialOutput, "INITIAL(b)");
    const EntityId initialDriver = initial.createVariable(ElementKind::Variable);
    initial.rename(initialDriver, "b");
    initial.setEquation(initialDriver, "active_initial(a + 1, 0)");
    Document previous;
    const EntityId previousOutput = previous.createVariable(ElementKind::Variable);
    previous.rename(previousOutput, "a");
    previous.setEquation(previousOutput, "PREVIOUS(b, 0)");
    const EntityId previousDriver = previous.createVariable(ElementKind::Variable);
    previous.rename(previousDriver, "b");
    previous.setEquation(previousDriver, "a + 1");
    Document sample;
    const EntityId sampleOutput = sample.createVariable(ElementKind::Variable);
    sample.rename(sampleOutput, "a");
    sample.setEquation(sampleOutput, "SAMPLE_IF_TRUE(0, 1, b)");
    const EntityId sampleDriver = sample.createVariable(ElementKind::Variable);
    sample.rename(sampleDriver, "b");
    sample.setEquation(sampleDriver, "active_initial(a + 1, 5)");
    if (!compileScenario(QStringLiteral("simple"), simple, count)
        || !compileScenario(QStringLiteral("active_initial"), active, count)
        || !compileScenario(QStringLiteral("delay"), delay, count)
        || !compileScenario(QStringLiteral("initial"), initial, count)
        || !compileScenario(QStringLiteral("previous"), previous, count)
        || !compileScenario(QStringLiteral("sample"), sample, count))
        return 3;

    std::unordered_map<EntityId, CompiledElementFormula> simpleFormulas;
    setFormula(simpleFormulas, 1, reference(10));
    if (!analysisScenario(QStringLiteral("simple"), simpleFormulas, count))
        return 4;

    std::vector<std::unique_ptr<FormulaNode>> activeArguments;
    activeArguments.push_back(reference(10));
    activeArguments.push_back(reference(11));
    std::unordered_map<EntityId, CompiledElementFormula> activeFormulas;
    setFormula(activeFormulas, 1, call(QStringLiteral("active_initial"), std::move(activeArguments)));
    if (!analysisScenario(QStringLiteral("active_initial"), activeFormulas, count))
        return 5;

    std::vector<std::unique_ptr<FormulaNode>> forecastArguments;
    forecastArguments.push_back(reference(10));
    forecastArguments.push_back(reference(11));
    forecastArguments.push_back(reference(12));
    std::unordered_map<EntityId, CompiledElementFormula> forecastFormulas;
    setFormula(forecastFormulas, 1, call(QStringLiteral("forecast"), std::move(forecastArguments)));
    if (!analysisScenario(QStringLiteral("forecast"), forecastFormulas, count))
        return 6;

    std::vector<std::unique_ptr<FormulaNode>> delayArguments;
    delayArguments.push_back(reference(10));
    delayArguments.push_back(reference(11));
    std::unordered_map<EntityId, CompiledElementFormula> delayFormulas;
    setFormula(delayFormulas, 1, call(QStringLiteral("smooth"), std::move(delayArguments)));
    if (!analysisScenario(QStringLiteral("delay"), delayFormulas, count))
        return 7;

    std::vector<std::unique_ptr<FormulaNode>> initialArguments;
    initialArguments.push_back(reference(10));
    std::unordered_map<EntityId, CompiledElementFormula> initialFormulas;
    setFormula(initialFormulas, 1, call(QStringLiteral("initial"), std::move(initialArguments)));
    if (!analysisScenario(QStringLiteral("initial"), initialFormulas, count))
        return 8;

    std::vector<std::unique_ptr<FormulaNode>> previousArguments;
    previousArguments.push_back(reference(10));
    previousArguments.push_back(reference(11));
    std::unordered_map<EntityId, CompiledElementFormula> previousFormulas;
    setFormula(previousFormulas, 1, call(QStringLiteral("previous"), std::move(previousArguments)));
    if (!analysisScenario(QStringLiteral("previous"), previousFormulas, count))
        return 9;

    std::vector<std::unique_ptr<FormulaNode>> sampleArguments;
    sampleArguments.push_back(reference(10));
    sampleArguments.push_back(reference(11));
    sampleArguments.push_back(reference(12));
    std::unordered_map<EntityId, CompiledElementFormula> sampleFormulas;
    setFormula(sampleFormulas, 1, call(QStringLiteral("sample_if_true"), std::move(sampleArguments)));
    if (!analysisScenario(QStringLiteral("sample"), sampleFormulas, count))
        return 10;
    return 0;
}

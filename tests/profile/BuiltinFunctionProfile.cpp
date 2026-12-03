#include <core/Document.h>
#include <core/formula/Binding.h>
#include <core/formula/Evaluation.h>
#include <core/formula/Formula.h>
#include <core/MissingValue.h>
#include <core/simulation/Simulation.h>

#include <QElapsedTimer>
#include <QTextStream>

#include <algorithm>
#include <cmath>

using namespace qds::core;

namespace {

int profileInitial(int iterations, int arraySize, bool array, CachedValueKind kind, QTextStream &out)
{
    Document document;
    document.defineDimension("N", arraySize);
    const std::size_t count = array ? static_cast<std::size_t>(arraySize) : 1;
    QVector<double> inputValues(arraySize);
    for (int index = 0; index < arraySize; ++index)
        inputValues[index] = index + 1.0;
    const Value input = array ? Value(ArrayValue {{"n"}, {static_cast<std::size_t>(arraySize)}, inputValues})
                              : Value(3.0);
    const QVector<QString> dimensions = array ? QVector<QString> {"n"} : QVector<QString> {};
    const QVector<std::size_t> shape = array ? QVector<std::size_t> {count} : QVector<std::size_t> {};
    QVector<CachedValuePlan> plans {{count, 0, dimensions, shape}};
    QVector<double> cachedValues(static_cast<int>(count), 0.0);
    QVector<bool> initialized(static_cast<int>(count), false);
    int inputReads = 0;
    EvaluationContext context;
    context.readDimension = [&document](const QString &name) { return document.findDimension(name); };
    context.readState = [&input, &inputReads](StateSlot id) -> std::optional<Value> {
        ++inputReads;
        return id == 1 ? std::optional<Value>(input) : std::nullopt;
    };
    context.cachedValuePlans = &plans;
    context.cachedValues = &cachedValues;
    context.cachedValueInitialized = &initialized;
    if (array)
        context.scope = {dimensions, {0}, QStringLiteral("output"), 0};

    std::vector<std::unique_ptr<FormulaNode>> arguments;
    arguments.push_back(std::make_unique<BoundReferenceNode>(
        ReferenceTargetKind::ModelVariable, QStringLiteral("input"), 1, 0, SourceSpan {}));
    const CachedValueNode formula(kind == CachedValueKind::Reinitial ? QStringLiteral("reinitial")
            : QStringLiteral("initial"), kind, std::size_t {0}, std::move(arguments), SourceSpan {});
    context.initialization = true;
    for (std::size_t flat = 0; flat < count; ++flat) {
        context.scope.elementIndex = flat;
        const EvaluationResult result = evaluateFormula(&formula, context);
        if (!result.value)
            return 6;
    }
    context.initialization = false;
    const int initializationReads = inputReads;

    QElapsedTimer timer;
    timer.start();
    double checksum = 0.0;
    for (int iteration = 0; iteration < iterations; ++iteration) {
        for (std::size_t flat = 0; flat < count; ++flat) {
            context.scope.elementIndex = flat;
            const EvaluationResult result = evaluateFormula(&formula, context);
            if (!result.value)
                return 7;
            checksum += *std::get_if<double>(&*result.value);
        }
    }
    const qint64 elapsedNs = timer.nsecsElapsed();
    if (inputReads != initializationReads)
        return 8;
    const double expected = array ? count * (count + 1.0) / 2.0 : 3.0;
    if (std::abs(checksum / iterations - expected) > 1e-9)
        return 9;
    out << (kind == CachedValueKind::Reinitial ? (array ? "reinitial_array" : "reinitial_scalar")
            : (array ? "initial_array" : "initial_scalar"))
        << ',' << iterations << ',' << arraySize << ','
        << QString::number(elapsedNs / 1e6, 'f', 6) << ','
        << QString::number(elapsedNs / double(iterations), 'f', 3) << ','
        << QString::number(checksum / iterations, 'g', 17) << ',' << initializationReads << '\n';
    return 0;
}

int profileSample(int iterations, int arraySize, bool array, bool update, QTextStream &out)
{
    const std::size_t count = array ? static_cast<std::size_t>(arraySize) : 1;
    const QVector<QString> dimensions = array ? QVector<QString> {"n"} : QVector<QString> {};
    const QVector<std::size_t> shape = array ? QVector<std::size_t> {count} : QVector<std::size_t> {};
    QVector<double> inputValues(arraySize, 3.0);
    QVector<double> initialValues(arraySize, -1.0);
    const Value input = array ? Value(ArrayValue {dimensions, shape, inputValues}) : Value(3.0);
    const Value initial = array ? Value(ArrayValue {dimensions, shape, initialValues}) : Value(-1.0);
    QVector<CachedValuePlan> plans {{count, 0, dimensions, shape}};
    QVector<double> cachedValues(static_cast<int>(count), 0.0);
    QVector<bool> initialized(static_cast<int>(count), false);
    int conditionReads = 0;
    int inputReads = 0;
    int initialReads = 0;
    EvaluationContext context;
    context.readState = [&](StateSlot id) -> std::optional<Value> {
        if (id == 1) {
            ++conditionReads;
            return update ? 1.0 : 0.0;
        }
        if (id == 2) {
            ++inputReads;
            return input;
        }
        if (id == 3) {
            ++initialReads;
            return initial;
        }
        return std::nullopt;
    };
    context.cachedValuePlans = &plans;
    context.cachedValues = &cachedValues;
    context.cachedValueInitialized = &initialized;
    if (array)
        context.scope = {dimensions, {0}, QStringLiteral("output"), 0};

    std::vector<std::unique_ptr<FormulaNode>> arguments;
    for (const EntityId id : {EntityId {1}, EntityId {2}, EntityId {3}}) {
        arguments.push_back(std::make_unique<BoundReferenceNode>(
            ReferenceTargetKind::ModelVariable, QStringLiteral("input"), id, 0, SourceSpan {}));
    }
    const CachedValueNode formula(QStringLiteral("sample_if_true"), CachedValueKind::SampleIfTrue, std::size_t {0},
        std::move(arguments), SourceSpan {});
    for (std::size_t flat = 0; flat < count; ++flat) {
        context.scope.elementIndex = flat;
        if (!evaluateFormula(&formula, context).value)
            return 40;
    }
    const int initialConditionReads = conditionReads;
    const int initialInputReads = inputReads;
    const int initialInitialReads = initialReads;

    QElapsedTimer timer;
    timer.start();
    double checksum = 0.0;
    for (int iteration = 0; iteration < iterations; ++iteration) {
        for (std::size_t flat = 0; flat < count; ++flat) {
            context.scope.elementIndex = flat;
            const EvaluationResult result = evaluateFormula(&formula, context);
            if (!result.value)
                return 41;
            checksum += *std::get_if<double>(&*result.value);
        }
    }
    const qint64 elapsedNs = timer.nsecsElapsed();
    const qint64 expectedReads = static_cast<qint64>(iterations) * count;
    if (conditionReads - initialConditionReads != expectedReads
        || inputReads - initialInputReads != (update ? expectedReads : 0)
        || initialReads != initialInitialReads)
        return 42;
    const double expected = update ? (array ? 3.0 * count : 3.0) : (array ? -1.0 * count : -1.0);
    if (std::abs(checksum / iterations - expected) > 1e-9)
        return 43;
    out << (array ? (update ? "sample_update_array" : "sample_hold_array")
            : (update ? "sample_update_scalar" : "sample_hold_scalar"))
        << ',' << iterations << ',' << arraySize << ',' << QString::number(elapsedNs / 1e6, 'f', 6) << ','
        << QString::number(elapsedNs / double(iterations), 'f', 3) << ','
        << QString::number(checksum / iterations, 'g', 17) << ',' << conditionReads - initialConditionReads << ','
        << inputReads - initialInputReads << ',' << initialReads - initialInitialReads << '\n';
    return 0;
}

int profilePrevious(int iterations, int arraySize, bool array, QTextStream &out)
{
    const std::size_t count = array ? static_cast<std::size_t>(arraySize) : 1;
    const QVector<QString> dimensions = array ? QVector<QString> {"n"} : QVector<QString> {};
    const QVector<std::size_t> shape = array ? QVector<std::size_t> {count} : QVector<std::size_t> {};
    QVector<double> initialValues(arraySize);
    for (int index = 0; index < arraySize; ++index)
        initialValues[index] = index + 1.0;
    const Value initial = array ? Value(ArrayValue {dimensions, shape, initialValues}) : Value(3.0);
    QVector<CachedValuePlan> plans {{count, 0, dimensions, shape}};
    QVector<double> cachedValues(static_cast<int>(count), 0.0);
    QVector<bool> initialized(static_cast<int>(count), false);
    int inputReads = 0;
    int initialReads = 0;
    EvaluationContext context;
    context.readState = [&](StateSlot id) -> std::optional<Value> {
        if (id == 1) {
            ++inputReads;
            return 9.0;
        }
        if (id == 2) {
            ++initialReads;
            return initial;
        }
        return std::nullopt;
    };
    context.cachedValuePlans = &plans;
    context.cachedValues = &cachedValues;
    context.cachedValueInitialized = &initialized;
    if (array)
        context.scope = {dimensions, {0}, QStringLiteral("output"), 0};

    std::vector<std::unique_ptr<FormulaNode>> arguments;
    arguments.push_back(std::make_unique<BoundReferenceNode>(
        ReferenceTargetKind::ModelVariable, QStringLiteral("input"), 1, 0, SourceSpan {}));
    arguments.push_back(std::make_unique<BoundReferenceNode>(
        ReferenceTargetKind::ModelVariable, QStringLiteral("initial"), 2, 0, SourceSpan {}));
    const CachedValueNode formula(QStringLiteral("previous"), CachedValueKind::Previous, std::size_t {0},
        std::move(arguments), SourceSpan {});
    for (std::size_t flat = 0; flat < count; ++flat) {
        context.scope.elementIndex = flat;
        if (!evaluateFormula(&formula, context).value)
            return 44;
    }
    const int initialInputReads = inputReads;
    const int initialInitialReads = initialReads;

    QElapsedTimer timer;
    timer.start();
    double checksum = 0.0;
    for (int iteration = 0; iteration < iterations; ++iteration) {
        for (std::size_t flat = 0; flat < count; ++flat) {
            context.scope.elementIndex = flat;
            const EvaluationResult result = evaluateFormula(&formula, context);
            if (!result.value)
                return 45;
            checksum += *std::get_if<double>(&*result.value);
        }
    }
    const qint64 elapsedNs = timer.nsecsElapsed();
    if (inputReads != initialInputReads || initialReads != initialInitialReads)
        return 46;
    const double expected = array ? count * (count + 1.0) / 2.0 : 3.0;
    if (std::abs(checksum / iterations - expected) > 1e-9)
        return 47;
    out << (array ? "previous_array" : "previous_scalar") << ',' << iterations << ',' << arraySize << ','
        << QString::number(elapsedNs / 1e6, 'f', 6) << ','
        << QString::number(elapsedNs / double(iterations), 'f', 3) << ','
        << QString::number(checksum / iterations, 'g', 17) << ",0," << inputReads - initialInputReads << ','
        << initialReads - initialInitialReads << '\n';
    return 0;
}

} // namespace

int main(int argc, char **argv)
{
    const int iterations = argc > 1 ? QString(argv[1]).toInt() : 1000000;
    const int arraySize = argc > 2 ? QString(argv[2]).toInt() : 16;
    if (iterations <= 0 || arraySize <= 0)
        return 2;

    Document document;
    document.defineDimension("N", arraySize);
    document.defineDimension("Profile", 4);
    QVector<double> values(arraySize);
    for (int index = 0; index < arraySize; ++index)
        values[index] = index + 1.0;
    const ArrayValue input {{"N"}, {static_cast<std::size_t>(arraySize)}, values};
    QVector<double> orderValues(arraySize);
    for (int index = 0; index < arraySize; ++index)
        orderValues[index] = arraySize - index - 1.0;
    const ArrayValue order {{"N"}, {static_cast<std::size_t>(arraySize)}, orderValues};
    QVector<double> matrixValues(arraySize * arraySize, 0.0);
    for (int index = 0; index < arraySize; ++index)
        matrixValues[index * arraySize + index] = 1.0;
    const ArrayValue matrixInput {{"n", "n"},
        {static_cast<std::size_t>(arraySize), static_cast<std::size_t>(arraySize)}, matrixValues};
    QVector<double> profileValues;
    for (int index = 0; index < arraySize; ++index)
        profileValues << 1.0 << arraySize / 2.0 << 2.0 << 0.0;
    const ArrayValue profileInput {{"N", "profile"}, {static_cast<std::size_t>(arraySize), 4}, profileValues};
    const ArrayValue priorityInput {{"N"}, {static_cast<std::size_t>(arraySize)}, QVector<double>(arraySize, 1.0)};
    EvaluationContext context;
    context.readDimension = [&document](const QString &name) { return document.findDimension(name); };
    int inputReads = 0;
    context.readVariable = [&input, &order, &matrixInput, &profileInput, &priorityInput, &inputReads](const QString &name) -> std::optional<Value> {
        ++inputReads;
        if (name == "input")
            return input;
        if (name == "order")
            return order;
        if (name == "matrix_input")
            return matrixInput;
        if (name == "profile_input")
            return profileInput;
        return name == "priority_input" ? std::optional<Value>(priorityInput) : std::nullopt;
    };

    const Formula scalarFormula = analyzeFormula("XIDZ(6, 0, 7) + ZIDZ(6, 0) + XIDZ(6, 3, 7) + ZIDZ(6, 3)");
    const Formula arrayFormula = analyzeFormula(
        "XIDZ(input, 0, 7) + ZIDZ(input, 0) + XIDZ(input, 2, 7) + ZIDZ(input, 2)");
    if (!scalarFormula.root() || !arrayFormula.root() || !scalarFormula.issues().isEmpty()
        || !arrayFormula.issues().isEmpty())
        return 3;

    QTextStream out(stdout);
    out << "scenario,iterations,array_size,total_ms,ns_per_iteration,checksum,input_reads\n";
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
            << QString::number(checksum / iterations, 'g', 17) << ",\n";
    }
    const Formula hyperbolicScalar = analyzeFormula("COSH(0.5) + SINH(0.5) + TANH(0.5)");
    const Formula hyperbolicArray = analyzeFormula("COSH(input / 10) + SINH(input / 10) + TANH(input / 10)");
    double hyperbolicArrayExpected = 0.0;
    for (int index = 0; index < arraySize; ++index) {
        const double value = (index + 1.0) / 10.0;
        hyperbolicArrayExpected += std::cosh(value) + std::sinh(value) + std::tanh(value);
    }
    for (int scenario = 0; scenario < 2; ++scenario) {
        const Formula &formula = scenario == 0 ? hyperbolicScalar : hyperbolicArray;
        QElapsedTimer timer;
        timer.start();
        double checksum = 0.0;
        for (int iteration = 0; iteration < iterations; ++iteration) {
            const EvaluationResult result = evaluateFormula(formula.root(), context);
            if (!result.value)
                return 48;
            if (scenario == 0)
                checksum += std::get<double>(*result.value);
            else {
                for (const double value : std::get<ArrayValue>(*result.value).values())
                    checksum += value;
            }
        }
        const qint64 elapsedNs = timer.nsecsElapsed();
        const double expected = scenario == 0 ? std::cosh(0.5) + std::sinh(0.5) + std::tanh(0.5)
            : hyperbolicArrayExpected;
        if (std::abs(checksum / iterations - expected) > 1e-9 * std::max(1.0, std::abs(expected))) {
            QTextStream(stderr) << "Hyperbolic checksum mismatch: actual "
                                << QString::number(checksum / iterations, 'g', 17)
                                << " expected " << QString::number(expected, 'g', 17) << "\n";
            return 49;
        }
        out << (scenario == 0 ? "hyperbolic_scalar" : "hyperbolic_array") << ','
            << iterations << ',' << arraySize << ',' << QString::number(elapsedNs / 1e6, 'f', 6) << ','
            << QString::number(elapsedNs / double(iterations), 'f', 3) << ','
            << QString::number(checksum / iterations, 'g', 17) << ",\n";
    }
    const Formula gammaScalar = analyzeFormula("GAMMA_LN(4)");
    const Formula gammaArray = analyzeFormula("GAMMA_LN(input)");
    double gammaArrayExpected = 0.0;
    for (int index = 0; index < arraySize; ++index)
        gammaArrayExpected += std::lgamma(index + 1.0);
    for (int scenario = 0; scenario < 2; ++scenario) {
        const Formula &formula = scenario == 0 ? gammaScalar : gammaArray;
        QElapsedTimer timer;
        timer.start();
        double checksum = 0.0;
        for (int iteration = 0; iteration < iterations; ++iteration) {
            const EvaluationResult result = evaluateFormula(formula.root(), context);
            if (!result.value)
                return 50;
            if (scenario == 0)
                checksum += std::get<double>(*result.value);
            else {
                for (const double value : std::get<ArrayValue>(*result.value).values())
                    checksum += value;
            }
        }
        const qint64 elapsedNs = timer.nsecsElapsed();
        const double expected = scenario == 0 ? std::lgamma(4.0) : gammaArrayExpected;
        if (std::abs(checksum / iterations - expected) > 1e-9 * std::max(1.0, std::abs(expected))) {
            QTextStream(stderr) << "Gamma checksum mismatch: actual "
                                << QString::number(checksum / iterations, 'g', 17)
                                << " expected " << QString::number(expected, 'g', 17) << "\n";
            return 51;
        }
        out << (scenario == 0 ? "gamma_ln_scalar" : "gamma_ln_array") << ','
            << iterations << ',' << arraySize << ',' << QString::number(elapsedNs / 1e6, 'f', 6) << ','
            << QString::number(elapsedNs / double(iterations), 'f', 3) << ','
            << QString::number(checksum / iterations, 'g', 17) << ",\n";
    }
    const Formula logScalar = analyzeFormula("LOG(4, 2)");
    const Formula logArray = analyzeFormula("LOG(input, 2)");
    double logArrayExpected = 0.0;
    for (int index = 0; index < arraySize; ++index)
        logArrayExpected += std::log(index + 1.0) / std::log(2.0);
    for (int scenario = 0; scenario < 2; ++scenario) {
        const Formula &formula = scenario == 0 ? logScalar : logArray;
        QElapsedTimer timer;
        timer.start();
        double checksum = 0.0;
        for (int iteration = 0; iteration < iterations; ++iteration) {
            const EvaluationResult result = evaluateFormula(formula.root(), context);
            if (!result.value)
                return 65;
            if (scenario == 0)
                checksum += std::get<double>(*result.value);
            else {
                for (const double value : std::get<ArrayValue>(*result.value).values())
                    checksum += value;
            }
        }
        const qint64 elapsedNs = timer.nsecsElapsed();
        const double expected = scenario == 0 ? 2.0 : logArrayExpected;
        if (std::abs(checksum / iterations - expected) > 1e-9 * std::max(1.0, std::abs(expected)))
            return 66;
        out << (scenario == 0 ? "log_base_scalar" : "log_base_array") << ','
            << iterations << ',' << arraySize << ',' << QString::number(elapsedNs / 1e6, 'f', 6) << ','
            << QString::number(elapsedNs / double(iterations), 'f', 3) << ','
            << QString::number(checksum / iterations, 'g', 17) << ",\n";
    }
    const Formula integerQuantumScalar = analyzeFormula("INTEGER(5.4) + QUANTUM(112.3, 10)");
    const Formula integerQuantumArray = analyzeFormula("INTEGER(input / 2) + QUANTUM(input, 2)");
    double integerQuantumArrayExpected = 0.0;
    for (int index = 0; index < arraySize; ++index)
        integerQuantumArrayExpected += std::trunc((index + 1.0) / 2.0) + 2.0 * std::trunc((index + 1.0) / 2.0);
    for (int scenario = 0; scenario < 2; ++scenario) {
        const Formula &formula = scenario == 0 ? integerQuantumScalar : integerQuantumArray;
        QElapsedTimer timer;
        timer.start();
        double checksum = 0.0;
        for (int iteration = 0; iteration < iterations; ++iteration) {
            const EvaluationResult result = evaluateFormula(formula.root(), context);
            if (!result.value)
                return 52;
            if (scenario == 0)
                checksum += std::get<double>(*result.value);
            else {
                for (const double value : std::get<ArrayValue>(*result.value).values())
                    checksum += value;
            }
        }
        const qint64 elapsedNs = timer.nsecsElapsed();
        const double expected = scenario == 0 ? 115.0 : integerQuantumArrayExpected;
        if (std::abs(checksum / iterations - expected) > 1e-9 * std::max(1.0, std::abs(expected)))
            return 53;
        out << (scenario == 0 ? "integer_quantum_scalar" : "integer_quantum_array") << ','
            << iterations << ',' << arraySize << ',' << QString::number(elapsedNs / 1e6, 'f', 6) << ','
            << QString::number(elapsedNs / double(iterations), 'f', 3) << ','
            << QString::number(checksum / iterations, 'g', 17) << ",\n";
    }
    const Formula aggregationFormula = analyzeFormula("PROD(input) + VMAX(input) + VMIN(input) + ELMCOUNT(N)");
    double aggregationExpected = 2.0 * arraySize + 1.0;
    double product = 1.0;
    for (int index = 0; index < arraySize; ++index)
        product *= index + 1.0;
    aggregationExpected += product;
    {
        QElapsedTimer timer;
        timer.start();
        double checksum = 0.0;
        for (int iteration = 0; iteration < iterations; ++iteration) {
            const EvaluationResult result = evaluateFormula(aggregationFormula.root(), context);
            if (!result.value)
                return 54;
            checksum += std::get<double>(*result.value);
        }
        const qint64 elapsedNs = timer.nsecsElapsed();
        if (std::abs(checksum / iterations - aggregationExpected) > 1e-9 * std::max(1.0, std::abs(aggregationExpected)))
            return 55;
        out << "array_aggregation," << iterations << ',' << arraySize << ','
            << QString::number(elapsedNs / 1e6, 'f', 6) << ','
            << QString::number(elapsedNs / double(iterations), 'f', 3) << ','
            << QString::number(checksum / iterations, 'g', 17) << ",\n";
    }
    Document lookupDocument;
    const EntityId lookup = lookupDocument.createLookup();
    lookupDocument.setLookup(lookup, LookupDefinition::create({0.0, 1.0, 2.0}, {1.0, 1.0, 2.0}, LookupKind::Continuous));
    const EntityId lookupOutput = lookupDocument.createVariable(ElementKind::Variable);
    lookupDocument.rename(lookupOutput, "output");
    lookupDocument.setEquation(lookupOutput,
        "lookup_area(Lookup1,0.5,2.5) + lookup_forward(Lookup1,1.5)"
        " + lookup_backward(Lookup1,1.5) + lookup_extrapolate(Lookup1,2.5)");
    lookupDocument.setSimulationSettings({0.0, 0.0, 1.0, 1.0});
    const SimulationCompileResult lookupCompiled = compileSimulation(lookupDocument);
    if (!lookupCompiled.plan)
        return 56;
    {
        QElapsedTimer timer;
        timer.start();
        double checksum = 0.0;
        for (int iteration = 0; iteration < iterations; ++iteration) {
            const SimulationRun run = SimulationRunner(*lookupCompiled.plan).run();
            if (run.status() != SimulationRunStatus::Completed)
                return 57;
            checksum += run.series("output").back();
        }
        const qint64 elapsedNs = timer.nsecsElapsed();
        if (std::abs(checksum / iterations - 8.5) > 1e-9) {
            QTextStream(stderr) << "Lookup checksum mismatch: "
                                << QString::number(checksum / iterations, 'g', 17) << "\n";
            return 58;
        }
        out << "lookup_operations," << iterations << ',' << arraySize << ','
            << QString::number(elapsedNs / 1e6, 'f', 6) << ','
            << QString::number(elapsedNs / double(iterations), 'f', 3) << ','
            << QString::number(checksum / iterations, 'g', 17) << ",\n";
    }
    Document lookupNaDocument;
    const EntityId lookupNa = lookupNaDocument.createLookup();
    lookupNaDocument.setLookup(lookupNa,
        LookupDefinition::create({0.0, 1.0, 2.0}, {1.0, 1.0, 2.0}, LookupKind::Continuous));
    const EntityId lookupNaOutput = lookupNaDocument.createVariable(ElementKind::Variable);
    lookupNaDocument.rename(lookupNaOutput, "output");
    lookupNaDocument.setEquation(lookupNaOutput, "lookup_invert(Lookup1,1) + lookup_slope(Lookup1,1.5,0)");
    lookupNaDocument.setSimulationSettings({0.0, 0.0, 1.0, 1.0});
    const SimulationCompileResult lookupNaCompiled = compileSimulation(lookupNaDocument);
    if (!lookupNaCompiled.plan)
        return 59;
    {
        QElapsedTimer timer;
        timer.start();
        double checksum = 0.0;
        for (int iteration = 0; iteration < iterations; ++iteration) {
            const SimulationRun run = SimulationRunner(*lookupNaCompiled.plan).run();
            if (run.status() != SimulationRunStatus::Completed)
                return 60;
            checksum += run.series("output").front();
        }
        const qint64 elapsedNs = timer.nsecsElapsed();
        if (std::abs(checksum / iterations - 1.0) > 1e-9)
            return 61;
        out << "lookup_na_operations," << iterations << ',' << arraySize << ','
            << QString::number(elapsedNs / 1e6, 'f', 6) << ','
            << QString::number(elapsedNs / double(iterations), 'f', 3) << ','
            << QString::number(checksum / iterations, 'g', 17) << ",\n";
    }
    const auto profileVector = [&](const QString &name, const Formula &formula, double expected, int expectedReads) {
        const int readsBefore = inputReads;
        QElapsedTimer timer;
        timer.start();
        double checksum = 0.0;
        for (int iteration = 0; iteration < iterations; ++iteration) {
            const EvaluationResult result = evaluateFormula(formula.root(), context);
            if (!result.value)
                return 59;
            for (const double value : std::get<ArrayValue>(*result.value).values())
                checksum += value;
        }
        const qint64 elapsedNs = timer.nsecsElapsed();
        if (std::abs(checksum / iterations - expected) > 1e-9 * std::max(1.0, std::abs(expected)))
            return 60;
        const int readsPerIteration = (inputReads - readsBefore) / iterations;
        if (readsPerIteration != expectedReads)
            return 61;
        out << name << ',' << iterations << ',' << arraySize << ','
            << QString::number(elapsedNs / 1e6, 'f', 6) << ','
            << QString::number(elapsedNs / double(iterations), 'f', 3) << ','
            << QString::number(checksum / iterations, 'g', 17) << ',' << readsPerIteration << "\n";
        return 0;
    };
    const double inputSum = arraySize * (arraySize + 1.0) / 2.0;
    double inputSquares = 0.0;
    for (int index = 0; index < arraySize; ++index)
        inputSquares += (index + 1.0) * (index + 1.0);
    if (const int status = profileVector(QStringLiteral("vector_elm_map"),
            analyzeFormula("VECTOR_ELM_MAP(input[1], input - 1)"), inputSum, 2))
        return status;
    if (const int status = profileVector(QStringLiteral("vector_lookup_linear"),
            analyzeFormula("VECTOR_LOOKUP(input[1], input, 1, " + QString::number(arraySize) + ", 0)"), inputSum, 2))
        return status;
    if (const int status = profileVector(QStringLiteral("vector_lookup_area_extrapolate"),
            analyzeFormula("VECTOR_LOOKUP(input[1], input, 1, " + QString::number(arraySize) + ", 7)"),
            (inputSquares - arraySize) / 2.0, 2))
        return status;
    if (const int status = profileVector(QStringLiteral("vector_lookup_na"),
            analyzeFormula("VECTOR_LOOKUP(input[1], 0*input+5, 1, " + QString::number(arraySize) + ", 5)"
                " + VECTOR_LOOKUP(input[1], 0*input+2.5, 1, " + QString::number(arraySize) + ", 6)"
                " + VECTOR_LOOKUP(input[1], 0*input+" + QString::number(arraySize + 1) + ", 1, "
                + QString::number(arraySize) + ", 8) + VECTOR_LOOKUP(input[1], 0*input+"
                + QString::number(arraySize + 1) + ", 1, " + QString::number(arraySize) + ", 9)"),
            arraySize * (arraySize + 8.0), 8))
        return status;
    if (const int status = profileVector(QStringLiteral("vector_sort_order"),
            analyzeFormula("VECTOR_SORT_ORDER(input, 1)"), arraySize * (arraySize - 1.0) / 2.0, 1))
        return status;
    if (const int status = profileVector(QStringLiteral("vector_rank"),
            analyzeFormula("VECTOR_RANK(input, 1)"), inputSum, 1))
        return status;
    if (const int status = profileVector(QStringLiteral("vector_reorder"),
            analyzeFormula("VECTOR_REORDER(input, order)"), inputSum, 2))
        return status;
    if (const int status = profileVector(QStringLiteral("invert_matrix"),
            analyzeFormula("INVERT_MATRIX(matrix_input, " + QString::number(arraySize) + ")"), arraySize, 1))
        return status;
    if (const int status = profileVector(QStringLiteral("allocate_by_priority"),
            analyzeFormula("ALLOCATE_BY_PRIORITY(input, input, " + QString::number(arraySize) + ", 1, "
                + QString::number(inputSum / 2.0) + ")"), inputSum / 2.0, 2))
        return status;
    if (const int status = profileVector(QStringLiteral("allocate_available"),
            analyzeFormula("ALLOCATE_AVAILABLE(input, profile_input, " + QString::number(inputSum / 2.0) + ")"),
            inputSum / 2.0, 2))
        return status;
    if (const int status = profileVector(QStringLiteral("alloc_p"),
            analyzeFormula("ALLOC_P(input, priority_input, 2, 1)"), inputSum / 2.0, 2))
        return status;
    {
        const Formula formula = analyzeFormula("MARKETP(input, priority_input, " + QString::number(arraySize)
            + ", 2, " + QString::number(inputSum / 2.0) + ")");
        const int readsBefore = inputReads;
        QElapsedTimer timer;
        timer.start();
        double checksum = 0.0;
        for (int iteration = 0; iteration < iterations; ++iteration) {
            const EvaluationResult result = evaluateFormula(formula.root(), context);
            if (!result.value)
                return 65;
            checksum += std::get<double>(*result.value);
        }
        const qint64 elapsedNs = timer.nsecsElapsed();
        if (std::abs(checksum / iterations - 1.0) > 1e-9)
            return 66;
        const int readsPerIteration = (inputReads - readsBefore) / iterations;
        if (readsPerIteration != 2)
            return 67;
        out << "marketp," << iterations << ',' << arraySize << ','
            << QString::number(elapsedNs / 1e6, 'f', 6) << ','
            << QString::number(elapsedNs / double(iterations), 'f', 3) << ','
            << QString::number(checksum / iterations, 'g', 17) << ',' << readsPerIteration << "\n";
    }
    if (const int status = profileVector(QStringLiteral("demand_at_price"),
            analyzeFormula("DEMAND_AT_PRICE(input, profile_input, " + QString::number(arraySize / 2.0) + ")"),
            inputSum / 2.0, 2))
        return status;
    double powerExpected = 0.0;
    double moduloExpected = 0.0;
    for (int index = 0; index < arraySize; ++index) {
        powerExpected += std::exp(1.25 * std::log(index + 1.0));
        moduloExpected += (index + 1) % 3;
    }
    if (const int status = profileVector(QStringLiteral("power_noninteger"),
            analyzeFormula("POWER(input, 1.25)"), powerExpected, 1))
        return status;
    if (const int status = profileVector(QStringLiteral("modulo"),
            analyzeFormula("MODULO(input, 3)"), moduloExpected, 1))
        return status;
    if (const int status = profileVector(QStringLiteral("supply_at_price"),
            analyzeFormula("SUPPLY_AT_PRICE(input, profile_input, " + QString::number(arraySize / 2.0) + ")"),
            inputSum / 2.0, 2))
        return status;
    if (const int status = profileVector(QStringLiteral("active_initial_runtime"),
            analyzeFormula("ACTIVE_INITIAL(input, 0)"), inputSum, 1))
        return status;
    if (const int status = profileVector(QStringLiteral("na_equality"),
            analyzeFormula("input = :NA:"), 0.0, 1))
        return status;
    {
        const Formula formula = analyzeFormula("VECTOR_SELECT(input[N!], input[N!], 0, 0, 0)");
        const int readsBefore = inputReads;
        QElapsedTimer timer;
        timer.start();
        double checksum = 0.0;
        for (int iteration = 0; iteration < iterations; ++iteration) {
            const EvaluationResult result = evaluateFormula(formula.root(), context);
            if (!result.value)
                return 62;
            checksum += std::get<double>(*result.value);
        }
        const qint64 elapsedNs = timer.nsecsElapsed();
        if (std::abs(checksum / iterations - inputSquares) > 1e-9 * inputSquares)
            return 63;
        const int readsPerIteration = (inputReads - readsBefore) / iterations;
        if (readsPerIteration != 2)
            return 64;
        out << "vector_select_weighted_sum," << iterations << ',' << arraySize << ','
            << QString::number(elapsedNs / 1e6, 'f', 6) << ','
            << QString::number(elapsedNs / double(iterations), 'f', 3) << ','
            << QString::number(checksum / iterations, 'g', 17) << ',' << readsPerIteration << "\n";
    }
    for (const CachedValueKind kind : {CachedValueKind::Initial, CachedValueKind::Reinitial}) {
        for (const bool array : {false, true}) {
            if (const int status = profileInitial(iterations, arraySize, array, kind, out))
                return status;
        }
    }
    out << "stateful_scenario,iterations,array_size,total_ms,ns_per_iteration,checksum,condition_reads,input_reads,initial_reads\n";
    for (const bool array : {false, true}) {
        for (const bool update : {false, true}) {
            if (const int status = profileSample(iterations, arraySize, array, update, out))
                return status;
        }
        if (const int status = profilePrevious(iterations, arraySize, array, out))
            return status;
    }
    return 0;
}

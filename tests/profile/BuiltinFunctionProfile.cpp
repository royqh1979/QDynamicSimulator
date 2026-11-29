#include <core/Document.h>
#include <core/formula/Binding.h>
#include <core/formula/Evaluation.h>
#include <core/formula/Formula.h>

#include <QElapsedTimer>
#include <QTextStream>

#include <cmath>

using namespace qds::core;

namespace {

int profileInitial(int iterations, int arraySize, bool array, QTextStream &out)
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
    const QVector<DelayPlan> plans {{DelayKind::Initial, count, 0, 1, false, false, dimensions, shape}};
    QVector<double> levels(static_cast<int>(count), 0.0);
    QVector<double> inputs(static_cast<int>(count), 0.0);
    QVector<double> times(static_cast<int>(count), 0.0);
    QVector<double> currentTimes(static_cast<int>(count), 0.0);
    QVector<double> outputs(static_cast<int>(count), 0.0);
    QVector<int> orders(static_cast<int>(count), 1);
    QVector<int> pointers(static_cast<int>(count), 0);
    QVector<bool> initialized(static_cast<int>(count), false);
    QVector<bool> touched(static_cast<int>(count), false);
    QVector<bool> outputValid(static_cast<int>(count), false);
    int inputReads = 0;
    EvaluationContext context;
    context.readDimension = [&document](const QString &name) { return document.findDimension(name); };
    context.readEntity = [&input, &inputReads](EntityId id) -> std::optional<Value> {
        ++inputReads;
        return id == 1 ? std::optional<Value>(input) : std::nullopt;
    };
    context.delayPlans = &plans;
    context.delayLevels = &levels;
    context.delayInputs = &inputs;
    context.delayTimes = &times;
    context.delayCurrentTimes = &currentTimes;
    context.delayOutputs = &outputs;
    context.delayOrders = &orders;
    context.delayPointers = &pointers;
    context.delayInitialized = &initialized;
    context.delayTouched = &touched;
    context.delayOutputValid = &outputValid;
    if (array)
        context.scope = {dimensions, {0}, QStringLiteral("output"), 0};

    std::vector<std::unique_ptr<FormulaNode>> arguments;
    arguments.push_back(std::make_unique<BoundReferenceNode>(
        BoundReferenceKind::Variable, QStringLiteral("input"), 1, 0, SourceSpan {}));
    const InitialNode formula(std::size_t {0}, std::move(arguments[0]), SourceSpan {});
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
    out << (array ? "initial_array" : "initial_scalar") << ',' << iterations << ',' << arraySize << ','
        << QString::number(elapsedNs / 1e6, 'f', 6) << ','
        << QString::number(elapsedNs / double(iterations), 'f', 3) << ','
        << QString::number(checksum / iterations, 'g', 17) << ',' << initializationReads << '\n';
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
    if (const int status = profileInitial(iterations, arraySize, false, out))
        return status;
    return profileInitial(iterations, arraySize, true, out);
}

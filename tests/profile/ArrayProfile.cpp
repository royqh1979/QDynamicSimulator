#include "../ExpandedEvaluation.h"

#include <core/Document.h>
#include <core/formula/Evaluation.h>
#include <core/formula/Formula.h>

#include <QElapsedTimer>
#include <QTextStream>

#include <atomic>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <new>

using namespace qds::core;

namespace {

std::atomic<std::size_t> allocationCount {0};
std::atomic<std::size_t> allocationBytes {0};

struct Scenario {
    QString name;
    QString equation;
    bool arrayResult = true;
    double expected = std::numeric_limits<double>::quiet_NaN();
    QVector<double> expectedValues;
    bool canonical = false;
};

} // namespace

void *operator new(std::size_t size)
{
    if (void *memory = std::malloc(size)) {
        allocationCount.fetch_add(1, std::memory_order_relaxed);
        allocationBytes.fetch_add(size, std::memory_order_relaxed);
        return memory;
    }
    throw std::bad_alloc();
}

void *operator new[](std::size_t size)
{
    if (void *memory = std::malloc(size)) {
        allocationCount.fetch_add(1, std::memory_order_relaxed);
        allocationBytes.fetch_add(size, std::memory_order_relaxed);
        return memory;
    }
    throw std::bad_alloc();
}

void operator delete(void *memory) noexcept { std::free(memory); }
void operator delete[](void *memory) noexcept { std::free(memory); }
void operator delete(void *memory, std::size_t) noexcept { std::free(memory); }
void operator delete[](void *memory, std::size_t) noexcept { std::free(memory); }

int main(int argc, char **argv)
{
    const int iterations = argc > 1 ? QString(argv[1]).toInt() : 100000;
    const int arraySize = argc > 2 ? QString(argv[2]).toInt() : 16;
    if (iterations <= 0 || arraySize <= 1)
        return 2;

    Document document;
    document.defineDimension("N", arraySize);
    document.defineDimension("M", 3);
    for (int index = 1; index <= 16; ++index) {
        MacroDefinitionData definition;
        definition.displayName = "Identity" + QString::number(index);
        definition.parameters = {{"x", {}}};
        definition.equations = {{definition.displayName, index == 1 ? QStringLiteral("x")
            : QStringLiteral("Identity%1(x)").arg(index - 1)}};
        if (!document.defineMacro(definition))
            return 3;
    }

    const EntityId macroOutput = document.createVariable(ElementKind::Variable);
    document.setDimensions(macroOutput, {"N"});
    document.setEquation(macroOutput, "Identity16(input)");
    MacroExpansionResult macroExpanded = expandSimulationModel(document);
    if (!macroExpanded.model)
        return 4;

    QVector<double> inputValues(arraySize);
    for (int index = 0; index < arraySize; ++index)
        inputValues[index] = index + 1.0;
    const ArrayValue input {{"N"}, {static_cast<std::size_t>(arraySize)}, inputValues};
    QVector<double> leftValues;
    QVector<double> rightValues;
    for (int m = 0; m < 3; ++m) {
        for (int n = 0; n < arraySize; ++n) {
            leftValues.push_back(leftValues.size() + 1.0);
            rightValues.push_back(0.0);
        }
    }
    for (int m = 0; m < 3; ++m) {
        for (int n = 0; n < arraySize; ++n)
            rightValues[n * 3 + m] = leftValues[m * arraySize + n];
    }
    const ArrayValue left {{"m", "n"}, {3, static_cast<std::size_t>(arraySize)}, leftValues};
    const ArrayValue right {{"n", "m"}, {static_cast<std::size_t>(arraySize), 3}, rightValues};
    const ArrayValue canonicalRight {{"n", "m"}, {static_cast<std::size_t>(arraySize), 3},
        ArrayStorage::physicalValues(rightValues, {"n", "m"},
            {static_cast<std::size_t>(arraySize), 3}, ArrayStorage::Order::Canonical)};
    QVector<double> expectedMatrix;
    for (const double value : leftValues)
        expectedMatrix.push_back(value * 2.0);
    EvaluationContext context;
    context.readDimension = [&document](const QString &name) { return document.findDimension(name); };
    context.readVariable = [&context, &input, &left, &right, &canonicalRight](const QString &name) -> std::optional<Value> {
        if (name == "input")
            return input;
        if (name == "left")
            return left;
        if (name == "right")
            return context.arrayStorageOrder == ArrayStorage::Order::Canonical ? canonicalRight : right;
        return std::nullopt;
    };
    const double inputSum = arraySize * (arraySize + 1.0) / 2.0;
    const double matrixSize = 3.0 * arraySize;
    const QVector<Scenario> scenarios {
        {"array_identity", "input", true, inputSum},
        {"array_expanded_macro_nested_16", "Identity16(input)", true, inputSum},
        {"array_broadcast", "input + 1", true, inputSum + arraySize},
        {"array_binary_same", "input + input", true, 2.0 * inputSum},
        {"array_subscript", "input[2]", false, 2.0},
        {"array_binary_reordered", "left + right", true, matrixSize * (matrixSize + 1.0), expectedMatrix},
        {"array_binary_reordered_canonical", "left + right", true, matrixSize * (matrixSize + 1.0),
            expectedMatrix, true}
    };
    QTextStream out(stdout);
    out << "scenario,iterations,array_size,total_ms,ns_per_iteration,checksum,allocations,allocated_bytes\n";
    for (const Scenario &scenario : scenarios) {
        context.arrayStorageOrder = scenario.canonical ? ArrayStorage::Order::Canonical : ArrayStorage::Order::Logical;
        const Formula formula = analyzeFormula(scenario.equation);
        if (!formula.root() || !formula.issues().isEmpty())
            return 4;
        allocationCount.store(0, std::memory_order_relaxed);
        allocationBytes.store(0, std::memory_order_relaxed);
        QElapsedTimer timer;
        timer.start();
        double checksum = 0.0;
        for (int iteration = 0; iteration < iterations; ++iteration) {
            const EvaluationResult result = scenario.name == "array_expanded_macro_nested_16"
                ? qds::test::evaluateExpanded(*macroExpanded.model, macroOutput, context)
                : evaluateFormula(formula.root(), context);
            if (!result.value) {
                QTextStream(stderr) << scenario.name << ':' << result.error << '\n';
                return 5;
            }
            if (scenario.arrayResult) {
                const auto *array = std::get_if<ArrayValue>(&*result.value);
                if (!array)
                    return 6;
                if (!scenario.expectedValues.isEmpty() && array->values() != scenario.expectedValues)
                    return 10;
                for (const double value : array->values())
                    checksum += value;
            } else {
                const auto *scalar = std::get_if<double>(&*result.value);
                if (!scalar)
                    return 7;
                checksum += *scalar;
            }
        }
        const qint64 elapsedNs = timer.nsecsElapsed();
        if (!std::isfinite(checksum))
            return 8;
        if (std::isfinite(scenario.expected)
            && std::abs(checksum / iterations - scenario.expected) > 1e-9 * scenario.expected)
            return 9;
        out << scenario.name << ',' << iterations << ',' << arraySize << ','
            << QString::number(elapsedNs / 1e6, 'f', 6) << ','
            << QString::number(elapsedNs / double(iterations), 'f', 3) << ','
            << QString::number(checksum / iterations, 'g', 17) << ','
            << allocationCount.load(std::memory_order_relaxed) << ','
            << allocationBytes.load(std::memory_order_relaxed) << '\n';
    }
    return 0;
}

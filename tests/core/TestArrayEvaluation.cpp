#include <core/formula/Analysis.h>
#include <core/formula/Evaluation.h>
#include <core/MissingValue.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <QString>
#include <unordered_map>
#include <QHash>
#include <QVector>

#include <QtTest>

using namespace qds::core;

namespace {

class TestArrayEvaluation : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void copyOnWrite();
    void movePreservesSharing();
    void formulaValuesUseCopyOnWrite();
    void subscriptAndSlices();
    void transposeAndBroadcast();
    void applyToAllScope();
    void arrayFunctions();
    void vectorSelect();
    void vectorOrdering();
    void invertMatrix();
    void allocateByPriority();
    void allocateAvailable();
    void allocPMarketP();
    void demandAtPrice();
    void supplyAtPrice();
    void arrayLiterals();
    void conditionsAndErrors();

private:
    EvaluationResult evaluate(const QString &equation);
    void setArray(const QString &name, QVector<QString> dimensions, QVector<std::size_t> shape,
        QVector<double> values);

    Document document;
    EvaluationContext context;
    QHash<QString, ArrayValue> arrays;
    EntityId a = 0;
    EntityId b = 0;
    EntityId c = 0;
    EntityId result = 0;
};

void TestArrayEvaluation::initTestCase()
{
    document.defineDimension("Location", {"Boston", "Chicago", "LA"});
    document.defineDimension("N", 2);
    a = document.createVariable(ElementKind::Variable);
    b = document.createVariable(ElementKind::Variable);
    c = document.createVariable(ElementKind::Variable);
    result = document.createVariable(ElementKind::Variable);
    document.rename(a, "A");
    document.rename(b, "B");
    document.rename(c, "C");
    document.rename(result, "Result");
    document.setDimensions(a, {"Location", "N"});
    document.setDimensions(b, {"N", "Location"});
    document.setDimensions(c, {"N"});
    document.setDimensions(result, {"Location", "N"});
    setArray("a", {"location", "n"}, {3, 2}, {1, 2, 3, 4, 5, 6});
    setArray("b", {"n", "location"}, {2, 3}, {10, 30, 50, 20, 40, 60});
    setArray("c", {"n"}, {2}, {7, 8});
    context.readDimension = [this](const QString &name) { return document.findDimension(name); };
    context.readVariable = [this](const QString &name) -> std::optional<Value> {
        const auto found = arrays.find(name);
        return found == arrays.end() ? std::nullopt : std::optional<Value>(found.value());
    };
    context.scope.dimensions = {"location", "n"};
}

void TestArrayEvaluation::setArray(const QString &name, QVector<QString> dimensions,
    QVector<std::size_t> shape, QVector<double> values)
{
    arrays[name] = {std::move(dimensions), std::move(shape), std::move(values)};
}

EvaluationResult TestArrayEvaluation::evaluate(const QString &equation)
{
    document.setEquation(result, equation);
    const auto *model = static_cast<const ModelElement *>(document.find(result));
    return evaluateFormula(model->formula().root(), context);
}

void expectScalar(const EvaluationResult &result, double expected)
{
    QVERIFY2(result.value.has_value(), qPrintable(result.error));
    const auto *scalar = std::get_if<double>(&*result.value);
    QVERIFY(scalar);
    QVERIFY(qAbs(*scalar - expected) < 1e-12);
}

void expectArray(const EvaluationResult &result, const QVector<QString> &dimensions,
    const QVector<std::size_t> &shape, const QVector<double> &values)
{
    QVERIFY2(result.value.has_value(), qPrintable(result.error));
    const auto *array = std::get_if<ArrayValue>(&*result.value);
    QVERIFY(array);
    QCOMPARE(array->dimensions(), dimensions);
    QCOMPARE(array->shape(), shape);
    QCOMPARE(array->values().size(), values.size());
    for (std::size_t index = 0; index < values.size(); ++index)
        QVERIFY2(qAbs(array->values()[index] - values[index]) < 1e-12,
            qPrintable(QStringLiteral("Array element %1: actual=%2 expected=%3")
                .arg(index).arg(array->values()[index]).arg(values[index])));
}

void TestArrayEvaluation::copyOnWrite()
{
    ArrayValue source {{"n"}, {3}, {1.0, 2.0, 3.0}};
    const double *sourceData = source.values().data();
    const QString *sourceDimensions = source.dimensions().data();
    const std::size_t *sourceShape = source.shape().data();

    ArrayValue copied = source;
    const ArrayValue &constCopied = copied;
    QCOMPARE(constCopied.values().data(), sourceData);
    QCOMPARE(constCopied.dimensions().data(), sourceDimensions);
    QCOMPARE(constCopied.shape().data(), sourceShape);

    copied.values()[1] = 20.0;
    QCOMPARE(copied.values().data() == sourceData, false);
    QCOMPARE(copied.dimensions().data(), sourceDimensions);
    QCOMPARE(copied.shape().data(), sourceShape);
    QCOMPARE(copied.dimensions(), source.dimensions());
    QCOMPARE(copied.shape(), source.shape());
    QCOMPARE(copied.values(), (QVector<double> {1.0, 20.0, 3.0}));
    QCOMPARE(source.values(), (QVector<double> {1.0, 2.0, 3.0}));

    double *detachedData = copied.values().data();
    copied.values()[2] = 30.0;
    QCOMPARE(copied.values().data(), detachedData);
    QCOMPARE(source.values(), (QVector<double> {1.0, 2.0, 3.0}));

    ArrayValue assigned {{"m"}, {1}, {9.0}};
    assigned = source;
    const ArrayValue &constAssigned = assigned;
    QCOMPARE(constAssigned.values().data(), sourceData);
    source.values()[0] = 10.0;
    QCOMPARE(source.values(), (QVector<double> {10.0, 2.0, 3.0}));
    QCOMPARE(assigned.values(), (QVector<double> {1.0, 2.0, 3.0}));
    QCOMPARE(copied.values(), (QVector<double> {1.0, 20.0, 30.0}));
}

void TestArrayEvaluation::movePreservesSharing()
{
    ArrayValue source {{"n"}, {2}, {4.0, 5.0}};
    const double *data = source.values().data();
    ArrayValue shared = source;
    const ArrayValue &constShared = shared;

    ArrayValue moveConstructed = std::move(source);
    const ArrayValue &constConstructed = moveConstructed;
    QCOMPARE(constConstructed.values().data(), data);
    QCOMPARE(constShared.values().data(), data);

    ArrayValue moveAssigned {{"m"}, {1}, {9.0}};
    moveAssigned = std::move(moveConstructed);
    const ArrayValue &constAssigned = moveAssigned;
    QCOMPARE(constAssigned.values().data(), data);
    QCOMPARE(constShared.values().data(), data);

    moveAssigned.values()[0] = 40.0;
    QCOMPARE(moveAssigned.values(), (QVector<double> {40.0, 5.0}));
    QCOMPARE(constShared.values(), (QVector<double> {4.0, 5.0}));
}

void TestArrayEvaluation::formulaValuesUseCopyOnWrite()
{
    const ArrayValue &source = arrays.constFind("a").value();
    const double *sourceData = source.values().data();

    EvaluationResult identity = evaluate("A");
    QVERIFY(identity.value);
    ArrayValue &identityArray = std::get<ArrayValue>(*identity.value);
    const ArrayValue &constIdentity = identityArray;
    QCOMPARE(constIdentity.values().data(), sourceData);
    identityArray.values()[0] = 100.0;
    QCOMPARE(identityArray.values().data() == sourceData, false);
    QCOMPARE(source.values().first(), 1.0);
    QCOMPARE(identityArray.values().first(), 100.0);

    const EvaluationResult calculated = evaluate("A * 2");
    QVERIFY(calculated.value);
    const auto &calculatedArray = std::get<ArrayValue>(*calculated.value);
    QVERIFY(calculatedArray.values().data() != sourceData);
    QCOMPARE(source.values(), (QVector<double> {1.0, 2.0, 3.0, 4.0, 5.0, 6.0}));
    QCOMPARE(calculatedArray.values(), (QVector<double> {2.0, 4.0, 6.0, 8.0, 10.0, 12.0}));
}

void TestArrayEvaluation::subscriptAndSlices()
{
    expectScalar(evaluate("A[1, 1]"), 1.0);
    expectScalar(evaluate("A[Boston, 2]"), 2.0);
    expectScalar(evaluate("A[Location.Chicago, 1]"), 3.0);
    expectScalar(evaluate("A[0, 1]"), 0.0);
    expectScalar(evaluate("A[1.5, 1]"), 0.0);
    expectArray(evaluate("A[1, *]"), {"n"}, {2}, {1, 2});
    expectArray(evaluate("A[2:3, 1]"), {"location"}, {2}, {3, 5});
    expectArray(evaluate("A[1]"), {"n"}, {2}, {1, 2});
}

void TestArrayEvaluation::transposeAndBroadcast()
{
    expectArray(evaluate("A'"), {"n", "location"}, {2, 3}, {1, 3, 5, 2, 4, 6});
    expectArray(evaluate("A + B"), {"location", "n"}, {3, 2}, {11, 22, 33, 44, 55, 66});
    expectArray(evaluate("A * 2"), {"location", "n"}, {3, 2}, {2, 4, 6, 8, 10, 12});
    expectArray(evaluate("2 * A"), {"location", "n"}, {3, 2}, {2, 4, 6, 8, 10, 12});
    expectArray(evaluate("12 / A"), {"location", "n"}, {3, 2}, {12, 6, 4, 3, 2.4, 2});
    setArray("b", {"location", "n"}, {3, 2}, {0, 2, 0, 3, 0, 6});
    expectArray(evaluate("ZIDZ(A, B)"), {"location", "n"}, {3, 2}, {0, 1, 0, 4.0 / 3.0, 0, 1});
    expectArray(evaluate("XIDZ(A, B, 9)"), {"location", "n"}, {3, 2}, {9, 1, 9, 4.0 / 3.0, 9, 1});
    expectArray(evaluate("ZIDZ(2, B)"), {"location", "n"}, {3, 2}, {0, 1, 0, 2.0 / 3.0, 0, 1.0 / 3.0});
    expectArray(evaluate("A > 3"), {"location", "n"}, {3, 2}, {0, 0, 0, 1, 1, 1});
    expectArray(evaluate("A + C"), {"location", "n"}, {3, 2}, {8, 10, 10, 12, 12, 14});
}

void TestArrayEvaluation::applyToAllScope()
{
    expectArray(evaluate("Location"), {"location", "n"}, {3, 2}, {1, 1, 2, 2, 3, 3});
    expectArray(evaluate("N"), {"location", "n"}, {3, 2}, {1, 2, 1, 2, 1, 2});
    expectArray(evaluate("A[Location, N]"), {"location", "n"}, {3, 2}, {1, 2, 3, 4, 5, 6});
    context.scope.indices = {2, 1};
    expectScalar(evaluate("A[Location, N]"), 6.0);
    expectScalar(evaluate("A[@1, @2]"), 6.0);
    expectScalar(evaluate("SUM(A[Location, *])"), 11.0);
    context.scope.indices = {1, 0};
    expectScalar(evaluate("SUM(A[Location, *])"), 7.0);
    expectScalar(evaluate("SUM(SQRT(A[Location, *]))"), std::sqrt(3.0) + 2.0);
    context.scope.indices.clear();
    context.scope.self = "result";
    setArray("result", {"location", "n"}, {3, 2}, {1, 2, 3, 4, 5, 6});
    expectScalar(evaluate("SIZE(SELF)"), 6.0);
    context.scope.self.clear();
    arrays.remove("result");
}

void TestArrayEvaluation::arrayFunctions()
{
    expectScalar(evaluate("SUM(A)"), 21.0);
    expectScalar(evaluate("MEAN(A)"), 3.5);
    expectScalar(evaluate("STDDEV(A)"), std::sqrt(35.0 / 12.0));
    expectScalar(evaluate("SIZE(A)"), 6.0);
    expectScalar(evaluate("MAX(A)"), 6.0);
    expectScalar(evaluate("MIN(A)"), 1.0);
    expectArray(evaluate("SQRT(A)"), {"location", "n"}, {3, 2},
        {1, std::sqrt(2.0), std::sqrt(3.0), 2, std::sqrt(5.0), std::sqrt(6.0)});
    expectArray(evaluate("TANH(A)"), {"location", "n"}, {3, 2},
        {std::tanh(1.0), std::tanh(2.0), std::tanh(3.0), std::tanh(4.0), std::tanh(5.0), std::tanh(6.0)});
    expectArray(evaluate("GAMMA_LN(A)"), {"location", "n"}, {3, 2},
        {std::lgamma(1.0), std::lgamma(2.0), std::lgamma(3.0), std::lgamma(4.0), std::lgamma(5.0), std::lgamma(6.0)});
    expectArray(evaluate("QUANTUM(A, 2)"), {"location", "n"}, {3, 2}, {0.0, 2.0, 2.0, 4.0, 4.0, 6.0});
    expectArray(evaluate("POWER(A, 2)"), {"location", "n"}, {3, 2}, {1.0, 4.0, 9.0, 16.0, 25.0, 36.0});
    expectArray(evaluate("LOG(A, 2)"), {"location", "n"}, {3, 2},
        {0.0, 1.0, std::log(3.0) / std::log(2.0), 2.0,
            std::log(5.0) / std::log(2.0), std::log(6.0) / std::log(2.0)});
    expectArray(evaluate("MODULO(A, 3)"), {"location", "n"}, {3, 2}, {1.0, 2.0, 0.0, 1.0, 2.0, 0.0});
    expectArray(evaluate("MODULO(-A, 3)"), {"location", "n"}, {3, 2}, {-1.0, -2.0, 0.0, -1.0, -2.0, 0.0});
    expectArray(evaluate("MODULO(A, 0)"), {"location", "n"}, {3, 2}, {0.0, 0.0, 0.0, 0.0, 0.0, 0.0});
    expectArray(evaluate("MODULO(A, -3)"), {"location", "n"}, {3, 2}, {0.0, 0.0, 0.0, 0.0, 0.0, 0.0});
    expectArray(evaluate("INTEGER(A / 2)"), {"location", "n"}, {3, 2}, {0.0, 1.0, 1.0, 2.0, 2.0, 3.0});
    expectScalar(evaluate("PROD(A)"), 720.0);
    expectScalar(evaluate("VMAX(A)"), 6.0);
    expectScalar(evaluate("VMIN(A)"), 1.0);
    expectScalar(evaluate("ELMCOUNT(Location)"), 3.0);
    QVERIFY(!evaluate("ELMCOUNT(A)").value);
    expectArray(evaluate("MAX(A, 2)"), {"location", "n"}, {3, 2}, {2, 2, 3, 4, 5, 6});

    setArray("a", {"location", "n"}, {3, 2}, {20, 10, 20, 10, 40, 30});
    setArray("b", {"n", "location"}, {2, 3}, {2, 2, 3, 1, 0, 1});
    expectScalar(evaluate("RANK(A, 1)"), 2.0);
    expectScalar(evaluate("RANK(A, 1, B)"), 4.0);
    expectScalar(evaluate("RANK(A, 0)"), 0.0);

    setArray("a", {"location", "n"}, {3, 2}, {1, 2, 3, 4, 5, 6});
    const double *sourceData = arrays.constFind("a")->values().constData();
    expectArray(evaluate("VECTOR_ELM_MAP(A[1, 1], A - 1)"), {"location", "n"}, {3, 2}, {1, 2, 3, 4, 5, 6});
    expectScalar(evaluate("VECTOR_ELM_MAP(A[1, 1], 4)"), 5.0);
    expectScalar(evaluate("VECTOR_ELM_MAP(A[2, 1], 0)"), 3.0);
    expectScalar(evaluate("VECTOR_ELM_MAP(A[2, 1], 3)"), 6.0);
    context.scope.dimensions = {"n"};
    setArray("c", {"n"}, {2}, {2, 1});
    expectArray(evaluate("VECTOR_ELM_MAP(A[1, *], C - 1)"), {"n"}, {2}, {2, 1});
    QCOMPARE(arrays.constFind("a")->values().constData(), sourceData);
    QVERIFY(!evaluate("VECTOR_ELM_MAP(1, 0)").value);
    QVERIFY(!evaluate("VECTOR_ELM_MAP(A[1, 1], -1)").value);
    QVERIFY(!evaluate("VECTOR_ELM_MAP(A[1, 1], 6)").value);
    QVERIFY(!evaluate("VECTOR_ELM_MAP(A[1, 1], 1.5)").value);

    setArray("c", {"n"}, {2}, {0.5, 1.5});
    expectArray(evaluate("VECTOR_LOOKUP(A[1, *], C, 0, 1, 0)"), {"n"}, {2}, {1.5, 2.0});
    expectArray(evaluate("VECTOR_LOOKUP(A[Location, 1], 0.5, 0, 1, 0)"), {"location"}, {3}, {1.5, 3.5, 5.5});
    expectArray(evaluate("VECTOR_LOOKUP(A[1, *], C, 0, 1, 1)"), {"n"}, {2}, {0.625, 2.5});
    expectArray(evaluate("VECTOR_LOOKUP(A[1, *], C, 0, 1, 2)"), {"n"}, {2}, {1.0, 2.0});
    expectArray(evaluate("VECTOR_LOOKUP(A[1, *], C, 0, 1, 3)"), {"n"}, {2}, {1.5, 2.5});
    expectArray(evaluate("VECTOR_LOOKUP(A[1, *], C, 0, 1, 4)"), {"n"}, {2}, {2.0, 2.0});
    expectArray(evaluate("VECTOR_LOOKUP(A[1, *], C, 0, 1, 7)"), {"n"}, {2}, {0.625, 2.625});
    QVERIFY(!evaluate("VECTOR_LOOKUP(A[1, 2], C, 0, 1, 0)").value);
    QVERIFY(!evaluate("VECTOR_LOOKUP(A, C, 0, 1, 0)").value);
    QVERIFY(!evaluate("VECTOR_LOOKUP(A[1, *], C, 1, 0, 0)").value);
    QVERIFY(!evaluate("VECTOR_LOOKUP(A[1, *], C, 0, 1, 0.5)").value);
    expectArray(evaluate("VECTOR_LOOKUP(A[1, *], C, 0, 1, 5)"), {"n"}, {2}, {missingValue(), 0.5});
    expectArray(evaluate("VECTOR_LOOKUP(A[1, *], C, 0, 1, 6)"), {"n"}, {2}, {1.0, missingValue()});
    expectArray(evaluate("VECTOR_LOOKUP(A[1, *], C, 0, 1, 8)"), {"n"}, {2}, {-0.5, 0.5});
    expectArray(evaluate("VECTOR_LOOKUP(A[1, *], C, 0, 1, 9)"), {"n"}, {2}, {1.0, 1.0});
    QVERIFY(!evaluate("VECTOR_LOOKUP(A[1, *], C, 0, 1, 10)").value);
    context.scope.dimensions = {"location", "n"};
}

void TestArrayEvaluation::vectorSelect()
{
    context.scope.dimensions = {"location", "n"};
    setArray("a", {"location", "n"}, {3, 2}, {0, 2, 0, 3, 4, 0});
    setArray("b", {"location", "n"}, {3, 2}, {1, 2, 3, 4, 5, 6});
    const double *sourceData = arrays.constFind("b")->values().constData();
    const QVector<double> expected {36.0, 960.0, 4.0, 20.0, 12.0, 160000.0, 11.0, 40.0, 2.0, 5.0, 11.0 / 3.0};
    for (int action = 0; action < expected.size(); ++action)
        expectScalar(evaluate(QStringLiteral("VECTOR_SELECT(A[Location!, N!], B[Location!, N!], -9, %1, 0)")
            .arg(action)), expected[action]);
    QCOMPARE(arrays.constFind("b")->values().constData(), sourceData);

    setArray("c", {"n"}, {2}, {7, 8});
    context.scope.dimensions = {"location"};
    expectArray(evaluate("VECTOR_SELECT(A[Location, N!], C[N!], -9, 0, 0)"),
        {"location"}, {3}, {16.0, 24.0, 28.0});
    expectArray(evaluate("VECTOR_SELECT(A[Location!, N], C[N!], -9, 0, 0)"),
        {"n"}, {2}, {60.0, 75.0});

    setArray("c", {"location"}, {3}, {10, 20, 30});
    context.scope.dimensions = {"n"};
    expectArray(evaluate("VECTOR_SELECT(A[Location!, N], C[Location!], -9, 0, 0)"),
        {"n"}, {2}, {120.0, 80.0});

    context.scope.dimensions = {"location", "n"};
    setArray("a", {"location", "n"}, {3, 2}, {0, 0, 0, 0, 0, 0});
    expectScalar(evaluate("VECTOR_SELECT(A[Location!, N!], B[Location!, N!], -9, 0, 0)"), -9.0);
    expectScalar(evaluate("VECTOR_SELECT(A[Location!, N!], B[Location!, N!], -9, 0, 2)"), -9.0);
    QVERIFY(!evaluate("VECTOR_SELECT(A[Location!, N!], B[Location!, N!], -9, 0, 1)").value);
    QVERIFY(!evaluate("VECTOR_SELECT(A[Location!, N!], B[Location!, N!], -9, 0, 3)").value);
    setArray("a", {"location", "n"}, {3, 2}, {0, 2, 0, 3, 4, 0});
    QVERIFY(!evaluate("VECTOR_SELECT(A[Location!, N!], B[Location!, N!], -9, 0, 2)").value);
    QVERIFY(!evaluate("VECTOR_SELECT(A[Location!, N!], B[Location!, N!], -9, 0, 3)").value);
    QVERIFY(!evaluate("VECTOR_SELECT(A[Location!, N!], B[Location!, N!], -9, 11, 0)").value);
    QVERIFY(!evaluate("VECTOR_SELECT(A[Location!, N!], B[Location!, N!], -9, 0, 4)").value);
    QVERIFY(!evaluate("VECTOR_SELECT(A, B, -9, 0, 0)").value);
}

void TestArrayEvaluation::vectorOrdering()
{
    context.scope.dimensions = {"location", "n"};
    setArray("a", {"location", "n"}, {2, 3}, {30, 10, 20, 3, 3, 1});
    const double *sourceData = arrays.constFind("a")->values().constData();
    expectArray(evaluate("VECTOR_SORT_ORDER(A, 1)"), {"location", "n"}, {2, 3}, {1, 2, 0, 2, 0, 1});
    expectArray(evaluate("VECTOR_SORT_ORDER(A, 0)"), {"location", "n"}, {2, 3}, {0, 2, 1, 0, 1, 2});
    expectArray(evaluate("VECTOR_RANK(A, 1)"), {"location", "n"}, {2, 3}, {3, 1, 2, 2, 3, 1});
    expectArray(evaluate("VECTOR_RANK(A, -1)"), {"location", "n"}, {2, 3}, {1, 3, 2, 1, 2, 3});
    expectArray(evaluate("VECTOR_REORDER(A, VECTOR_SORT_ORDER(A, 1))"),
        {"location", "n"}, {2, 3}, {10, 20, 30, 1, 3, 3});
    QCOMPARE(arrays.constFind("a")->values().constData(), sourceData);
    QVERIFY(!evaluate("VECTOR_SORT_ORDER(1, 1)").value);
    QVERIFY(!evaluate("VECTOR_RANK(A, INF)").value);

    setArray("b", {"location", "n"}, {2, 3}, {2, 0, 1, 0, 2, 1});
    expectArray(evaluate("VECTOR_REORDER(A, B)"), {"location", "n"}, {2, 3}, {20, 30, 10, 3, 1, 3});
    setArray("b", {"location", "n"}, {2, 3}, {2, 0, 1, 0, 2, 3});
    QVERIFY(!evaluate("VECTOR_REORDER(A, B)").value);
    setArray("b", {"location", "n"}, {2, 3}, {2, 0, 1, 0, 2, 1.5});
    QVERIFY(!evaluate("VECTOR_REORDER(A, B)").value);
    setArray("b", {"n"}, {2}, {0, 1});
    QVERIFY(!evaluate("VECTOR_REORDER(A, B)").value);
}

void TestArrayEvaluation::invertMatrix()
{
    context.scope.dimensions = {"location", "n"};
    setArray("a", {"n", "n"}, {2, 2}, {1, 2, 3, 4});
    const double *sourceData = arrays.constFind("a")->values().constData();
    expectArray(evaluate("INVERT_MATRIX(A, 2)"), {"n", "n"}, {2, 2}, {-2, 1, 1.5, -0.5});
    QCOMPARE(arrays.constFind("a")->values().constData(), sourceData);
    QVERIFY(!evaluate("INVERT_MATRIX(A, 3)").value);
    QVERIFY(!evaluate("INVERT_MATRIX(C, 2)").value);
    setArray("a", {"n", "n"}, {2, 2}, {1, 2, 2, 4});
    QVERIFY(!evaluate("INVERT_MATRIX(A, 2)").value);
    setArray("a", {"n", "n"}, {2, 2}, {1, std::numeric_limits<double>::quiet_NaN(), 3, 4});
    QVERIFY(!evaluate("INVERT_MATRIX(A, 2)").value);
    setArray("a", {"n", "n"}, {2, 2}, {1, std::numeric_limits<double>::infinity(), 3, 4});
    QVERIFY(!evaluate("INVERT_MATRIX(A, 2)").value);
}

void TestArrayEvaluation::allocateByPriority()
{
    context.scope.dimensions = {"location", "n"};
    setArray("a", {"location"}, {3}, {10, 6, 3});
    setArray("b", {"location"}, {3}, {2, 4, 3});
    const double *sourceData = arrays.constFind("a")->values().constData();
    expectArray(evaluate("ALLOCATE_BY_PRIORITY(A, B, 3, 1, 19)"), {"location"}, {3}, {10, 6, 3});
    expectArray(evaluate("ALLOCATE_BY_PRIORITY(A, B, 3, 1, 0)"), {"location"}, {3}, {0, 0, 0});
    expectArray(evaluate("ALLOCATE_BY_PRIORITY(A, B, 3, 1, 8)"), {"location"}, {3}, {0, 6, 2});
    expectArray(evaluate("ALLOCATE_BY_PRIORITY(A, B, 3, 1, 10)"), {"location"}, {3}, {1, 6, 3});
    expectArray(evaluate("ALLOCATE_BY_PRIORITY(A, B, 3, 1, 18)"), {"location"}, {3}, {9, 6, 3});
    setArray("b", {"location"}, {3}, {2, 2, 2});
    expectArray(evaluate("ALLOCATE_BY_PRIORITY(A, B, 3, 1, 9.5)"), {"location"}, {3}, {5, 3, 1.5});
    QCOMPARE(arrays.constFind("a")->values().constData(), sourceData);
    QVERIFY(!evaluate("ALLOCATE_BY_PRIORITY(A, B, 4, 1, 2)").value);
    QVERIFY(!evaluate("ALLOCATE_BY_PRIORITY(A, B, 3, 0, 2)").value);
    QVERIFY(!evaluate("ALLOCATE_BY_PRIORITY(A, B, 3, 1, -1)").value);
    setArray("a", {"location"}, {3}, {10, -6, 3});
    QVERIFY(!evaluate("ALLOCATE_BY_PRIORITY(A, B, 3, 1, 2)").value);
}

void TestArrayEvaluation::allocateAvailable()
{
    context.scope.dimensions = {"location", "n"};
    document.defineDimension("Profile", 4);
    setArray("a", {"location"}, {3}, {500, 300, 750});
    setArray("b", {"location", "profile"}, {3, 4}, {1, 5, 2, 0, 1, 5, 2, 0, 1, 5, 2, 0});
    const double *sourceData = arrays.constFind("a")->values().constData();
    expectArray(evaluate("ALLOCATE_AVAILABLE(A, B, 0)"), {"location"}, {3}, {0, 0, 0});
    expectArray(evaluate("ALLOCATE_AVAILABLE(A, B, 775)"), {"location"}, {3}, {250, 150, 375});
    expectArray(evaluate("ALLOCATE_AVAILABLE(A, B, 2000)"), {"location"}, {3}, {500, 300, 750});
    QCOMPARE(arrays.constFind("a")->values().constData(), sourceData);
    QVERIFY(!evaluate("ALLOCATE_AVAILABLE(A, B, -1)").value);
    setArray("b", {"location", "profile"}, {3, 4}, {11, 5, 2, 0, 1, 5, 2, 0, 1, 5, 2, 0});
    QVERIFY(!evaluate("ALLOCATE_AVAILABLE(A, B, 10)").value);
    setArray("b", {"location", "profile"}, {3, 4}, {1, 5, 0, 0, 1, 5, 2, 0, 1, 5, 2, 0});
    QVERIFY(!evaluate("ALLOCATE_AVAILABLE(A, B, 10)").value);
    setArray("a", {"location"}, {3}, {500, -300, 750});
    QVERIFY(!evaluate("ALLOCATE_AVAILABLE(A, B, 10)").value);
}

void TestArrayEvaluation::allocPMarketP()
{
    context.scope.dimensions = {"location", "n"};
    setArray("a", {"location"}, {3}, {3, 2, 4});
    setArray("b", {"location"}, {3}, {1, 2, 3});
    expectArray(evaluate("ALLOC_P(A, B, 1, 2.25)"), {"location"}, {3}, {0, 0.5, 4});
    expectArray(evaluate("ALLOC_P(A, B, 1, 0.5)"), {"location"}, {3}, {3, 2, 4});
    expectArray(evaluate("ALLOC_P(A, B, 1, 3.5)"), {"location"}, {3}, {0, 0, 0});
    expectScalar(evaluate("MARKETP(A, B, 3, 1, 4.5)"), 2.25);
    expectScalar(evaluate("MARKETP(A, B, 3, 1, 0)"), 3.5);
    expectScalar(evaluate("MARKETP(A, B, 3, 1, 9)"), 0.5);
    expectArray(evaluate("ALLOCATE_BY_PRIORITY(A, B, 3, 1, 4.5)"), {"location"}, {3}, {0, 0.5, 4});
    QVERIFY(!evaluate("ALLOC_P(A, B, 0, 1)").value);
    QVERIFY(!evaluate("MARKETP(A, B, 4, 1, 1)").value);
    QVERIFY(!evaluate("MARKETP(A, B, 3, 0, 1)").value);
    QVERIFY(!evaluate("MARKETP(A, B, 3, 1, -1)").value);
}

void TestArrayEvaluation::demandAtPrice()
{
    context.scope.dimensions = {"location", "n"};
    if (!document.findDimension("Profile"))
        document.defineDimension("Profile", 4);
    setArray("a", {"location"}, {3}, {500, 300, 750});
    const QVector<double> multipliers {1.0, 0.75, 0.875, 0.5, 0.5, 0.25};
    for (int type = 0; type <= 5; ++type) {
        const double extra = type == 5 ? 2.0 : 0.0;
        double price = 1.5;
        if (type == 0)
            price = 100.0;
        else if (type == 3 || type == 4)
            price = 2.0;
        else if (type == 5)
            price = 4.0;
        QVector<double> values;
        for (int index = 0; index < 3; ++index)
            values << type << 2.0 << (type == 5 ? 1.0 : 2.0) << extra;
        setArray("b", {"location", "profile"}, {3, 4}, values);
        expectArray(evaluate(QStringLiteral("DEMAND_AT_PRICE(A, B, %1)").arg(price)), {"location"}, {3},
            {500 * multipliers[type], 300 * multipliers[type], 750 * multipliers[type]});
    }
    setArray("b", {"location", "profile"}, {3, 4}, {6, 2, 1, 0, 0, 2, 1, 0, 0, 2, 1, 0});
    QVERIFY(!evaluate("DEMAND_AT_PRICE(A, B, 1)").value);
    setArray("a", {"location"}, {3}, {500, -300, 750});
    QVERIFY(!evaluate("DEMAND_AT_PRICE(A, B, 1)").value);
}

void TestArrayEvaluation::supplyAtPrice()
{
    context.scope.dimensions = {"location"};
    if (!document.findDimension("Profile"))
        document.defineDimension("Profile", 4);
    setArray("a", {"location"}, {3}, {500, 300, 750});
    const QVector<double> multipliers {1.0, 0.25, 0.125, 0.5, 0.5, 0.0625};
    for (int type = 0; type <= 5; ++type) {
        const double extra = type == 5 ? 2.0 : 0.0;
        const double price = type == 5 ? 1.0 : (type == 3 || type == 4 ? 2.0 : 1.5);
        QVector<double> values;
        for (int index = 0; index < 3; ++index)
            values << type << (type == 5 ? 4.0 : 2.0) << 2.0 << extra;
        setArray("b", {"location", "profile"}, {3, 4}, values);
        expectArray(evaluate(QStringLiteral("SUPPLY_AT_PRICE(A, B, %1)").arg(price)), {"location"}, {3},
            {500 * multipliers[type], 300 * multipliers[type], 750 * multipliers[type]});
    }
    setArray("b", {"location", "profile"}, {3, 4}, {6, 2, 1, 0, 0, 2, 1, 0, 0, 2, 1, 0});
    QVERIFY(!evaluate("SUPPLY_AT_PRICE(A, B, 1)").value);
    setArray("a", {"location"}, {3}, {500, -300, 750});
    QVERIFY(!evaluate("SUPPLY_AT_PRICE(A, B, 1)").value);
    context.scope.dimensions = {"location", "n"};
}

void TestArrayEvaluation::arrayLiterals()
{
    expectArray(evaluate("1, 2, 3, 4, 5, 6"), {"location", "n"}, {3, 2}, {1, 2, 3, 4, 5, 6});
    expectArray(evaluate("1, 2 + 3, 3, 4, 5, 6"), {"location", "n"}, {3, 2}, {1, 5, 3, 4, 5, 6});
    context.scope.indices = {2, 1};
    expectScalar(evaluate("1, 2, 3, 4, 5, 6"), 6.0);
    context.scope.indices.clear();
    QVERIFY(!evaluate("1, 2").value);
    context.scope.dimensions.clear();
    QVERIFY(!evaluate("1, 2, 3, 4, 5, 6").value);
    context.scope.dimensions = {"location", "n"};
}

void TestArrayEvaluation::conditionsAndErrors()
{
    setArray("a", {"location", "n"}, {3, 2}, {1, 2, 3, 4, 5, 6});
    expectArray(evaluate("IF A > 3 THEN A ELSE 0"), {"location", "n"}, {3, 2}, {0, 0, 0, 4, 5, 6});
    expectArray(evaluate("(A > 3) AND 1"), {"location", "n"}, {3, 2}, {0, 0, 0, 1, 1, 1});
    setArray("a", {"location", "n"}, {2, 2}, {1, 2, 3, 4});
    QVERIFY(!evaluate("A + 1").value);
    setArray("a", {"location", "n"}, {3, 2}, {1, 2, 3, 4, 5, 6});
    context.scope.indices = {0, 0};
    context.scope.dimensions.clear();
    QVERIFY(!evaluate("Location").value);

    const ArrayValue first {{"n"}, {1}, {std::numeric_limits<double>::quiet_NaN()}};
    const ArrayValue shared = first;
    QVERIFY(first == shared);
    const ArrayValue second {{"n"}, {1}, {std::numeric_limits<double>::quiet_NaN()}};
    QVERIFY(!(first == second));
    const ArrayValue third {{"n"}, {1}, {1.0}};
    const ArrayValue fourth {{"n"}, {1}, {1.0}};
    QVERIFY(third == fourth);

    context.scope = {{"location", "n"}, {}, "result", 0};
    setArray("a", {"location", "n"}, {3, 2}, {1.0, 2.0, 3.0, 4.0, 5.0, 6.0});
    expectArray(evaluate("A = :NA:"), {"location", "n"}, {3, 2}, {0.0, 0.0, 0.0, 0.0, 0.0, 0.0});
    expectArray(evaluate("A + 1"), {"location", "n"}, {3, 2}, {2.0, 3.0, 4.0, 5.0, 6.0, 7.0});
    QVERIFY(!evaluate("A + :NA:").value);
    QVERIFY(!evaluate(":NA: + A").value);
    const EvaluationResult broadcastMissing = evaluate("IF N = 2 THEN :NA: ELSE A");
    QVERIFY(!broadcastMissing.value);
    QCOMPARE(broadcastMissing.error, QStringLiteral("NA cannot be broadcast to an array"));
}

} // namespace

QObject *createTestArrayEvaluation()
{
    return new TestArrayEvaluation;
}
#include "TestArrayEvaluation.moc"

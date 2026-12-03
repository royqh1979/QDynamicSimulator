#pragma once

#include <QVector>

#include <cstddef>
#include <optional>

namespace qds::core {

enum class LookupKind {
    Continuous,
    Extrapolate,
    Discrete
};

class LookupDefinition
{
public:
    static std::optional<LookupDefinition> create(QVector<double> x, QVector<double> y, LookupKind kind);

    LookupKind kind() const { return m_kind; }
    const QVector<double> &x() const { return m_x; }
    const QVector<double> &y() const { return m_y; }
    double evaluate(double input) const;
    double evaluateExtrapolate(double input) const;
    double evaluateForward(double input) const;
    double evaluateBackward(double input) const;
    double area(double start, double end) const;
    double areaExtrapolate(double start, double end) const;
    double invert(double output) const;
    double invertExtrapolate(double output) const;
    double slope(double input, int mode) const;

    bool operator==(const LookupDefinition &other) const
    {
        return m_kind == other.m_kind && m_x == other.m_x && m_y == other.m_y;
    }
    bool operator!=(const LookupDefinition &other) const { return !(*this == other); }

private:
    LookupDefinition(QVector<double> x, QVector<double> y, LookupKind kind);
    double valueAt(double input, bool extrapolate) const;
    double areaImpl(double start, double end, bool extrapolate) const;

    LookupKind m_kind;
    QVector<double> m_x;
    QVector<double> m_y;
};

} // namespace qds::core

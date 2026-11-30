#pragma once

#include <core/formula/Formula.h>

#include <QString>
#include <QVector>

#include <cstddef>
#include <map>
#include <memory>
#include <utility>
#include <vector>

namespace qds::core {

struct MacroSignature {
    QString nameKey;
    int parameterCount = 0;
    int outputCount = 1;

    bool operator==(const MacroSignature &other) const
    {
        return nameKey == other.nameKey && parameterCount == other.parameterCount && outputCount == other.outputCount;
    }
    bool operator<(const MacroSignature &other) const
    {
        if (nameKey != other.nameKey)
            return nameKey < other.nameKey;
        if (parameterCount != other.parameterCount)
            return parameterCount < other.parameterCount;
        return outputCount < other.outputCount;
    }
};

struct MacroParameterData {
    QString displayName;
    QString defaultEquation;
};

struct MacroOutputData {
    QString displayName;
};

struct MacroEquationData {
    QString displayName;
    QString equation;
};

struct MacroDefinitionData {
    MacroDefinitionData() = default;
    MacroDefinitionData(QString name, std::vector<MacroParameterData> parameters, QString equation,
        std::vector<MacroOutputData> outputs = {})
        : displayName(std::move(name))
        , parameters(std::move(parameters))
        , outputs(std::move(outputs))
    {
        equations.push_back({displayName, std::move(equation)});
    }

    QString displayName;
    std::vector<MacroParameterData> parameters;
    std::vector<MacroEquationData> equations;
    std::vector<MacroOutputData> outputs;
};

class MacroParameter
{
public:
    MacroParameter(QString displayName, QString nameKey, Formula defaultFormula = {})
        : m_displayName(std::move(displayName))
        , m_nameKey(std::move(nameKey))
        , m_defaultFormula(std::move(defaultFormula))
    {
    }

    const QString &displayName() const { return m_displayName; }
    const QString &nameKey() const { return m_nameKey; }
    const Formula &defaultFormula() const { return m_defaultFormula; }
    const QString &defaultEquation() const { return m_defaultFormula.source(); }

private:
    QString m_displayName;
    QString m_nameKey;
    Formula m_defaultFormula;
};

class MacroOutput
{
public:
    MacroOutput(QString displayName, QString nameKey)
        : m_displayName(std::move(displayName))
        , m_nameKey(std::move(nameKey))
    {
    }

    const QString &displayName() const { return m_displayName; }
    const QString &nameKey() const { return m_nameKey; }

private:
    QString m_displayName;
    QString m_nameKey;
};

class MacroEquation
{
public:
    MacroEquation(QString displayName, QString nameKey, Formula formula)
        : m_displayName(std::move(displayName))
        , m_nameKey(std::move(nameKey))
        , m_formula(std::move(formula))
    {
    }

    const QString &displayName() const { return m_displayName; }
    const QString &nameKey() const { return m_nameKey; }
    const Formula &formula() const { return m_formula; }

private:
    QString m_displayName;
    QString m_nameKey;
    Formula m_formula;
};

class MacroDefinition
{
public:
    MacroDefinition(QString displayName, QString nameKey, std::vector<MacroParameter> parameters,
        std::vector<MacroEquation> equations, std::vector<MacroOutput> outputs = {})
        : m_displayName(std::move(displayName))
        , m_nameKey(std::move(nameKey))
        , m_parameters(std::move(parameters))
        , m_equations(std::move(equations))
        , m_outputs(std::move(outputs))
    {
    }

    MacroDefinition(const MacroDefinition &) = delete;
    MacroDefinition &operator=(const MacroDefinition &) = delete;
    MacroDefinition(MacroDefinition &&) noexcept = default;
    MacroDefinition &operator=(MacroDefinition &&) noexcept = default;

    const QString &displayName() const { return m_displayName; }
    const QString &nameKey() const { return m_nameKey; }
    const std::vector<MacroParameter> &parameters() const { return m_parameters; }
    const std::vector<MacroOutput> &outputs() const { return m_outputs; }
    const std::vector<MacroEquation> &equations() const { return m_equations; }

    MacroSignature signature() const { return {nameKey(), int(parameters().size()), int(outputs().size()) + 1}; }

    int requiredArguments() const
    {
        int count = parameters().size();
        while (count > 0 && !m_parameters[count - 1].defaultFormula().source().isEmpty())
            --count;
        return count;
    }

    MacroDefinitionData data() const
    {
        MacroDefinitionData result;
        result.displayName = displayName();
        for (const MacroParameter &parameter : parameters())
            result.parameters.push_back({parameter.displayName(), parameter.defaultEquation()});
        for (const MacroEquation &equation : equations())
            result.equations.push_back({equation.displayName(), equation.formula().source()});
        for (const MacroOutput &output : outputs())
            result.outputs.push_back({output.displayName()});
        return result;
    }

private:
    QString m_displayName;
    QString m_nameKey;
    std::vector<MacroParameter> m_parameters;
    std::vector<MacroEquation> m_equations;
    std::vector<MacroOutput> m_outputs;
};

struct MacroExecutionOrder {
    QVector<std::size_t> equations;
    bool acyclic = false;
};

MacroExecutionOrder macroExecutionOrder(const MacroDefinition &definition);

class MacroRange
{
    using Store = std::map<MacroSignature, std::unique_ptr<MacroDefinition>>;

public:
    class Iterator
    {
    public:
        explicit Iterator(Store::const_iterator current)
            : m_current(current)
        {
        }
        const MacroDefinition &operator*() const { return *m_current->second; }
        const MacroDefinition *operator->() const { return m_current->second.get(); }
        Iterator &operator++()
        {
            ++m_current;
            return *this;
        }
        bool operator==(const Iterator &other) const { return m_current == other.m_current; }
        bool operator!=(const Iterator &other) const { return !(*this == other); }

    private:
        Store::const_iterator m_current;
    };

    explicit MacroRange(const Store &macros)
        : m_macros(macros)
    {
    }

    Iterator begin() const { return Iterator(m_macros.begin()); }
    Iterator end() const { return Iterator(m_macros.end()); }
    bool isEmpty() const { return m_macros.empty(); }
    bool empty() const { return isEmpty(); }
    std::size_t size() const { return m_macros.size(); }

private:
    const Store &m_macros;
};

} // namespace qds::core

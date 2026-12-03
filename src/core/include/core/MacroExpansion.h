#pragma once

#include <core/Dimension.h>
#include <core/Macro.h>
#include <core/Model.h>
#include <core/Validation.h>

#include <QHash>
#include <QVector>

#include <optional>
#include <vector>

namespace qds::core {

class MacroExpander;
class ExpandedFormulaOptimizer;

class ExpandedVariable
{
public:
    EntityId id() const { return m_id; }
    ElementKind kind() const { return m_kind; }
    const QString &displayName() const { return m_displayName; }
    const QString &nameKey() const { return m_nameKey; }
    const QString &unit() const { return m_unit; }
    const Formula &formula() const { return m_formula; }
    const Formula &initialFormula() const { return m_initialFormula; }
    const std::vector<ArrayElementFormula> &elementEquations() const { return m_elementEquations; }
    const std::optional<LookupDefinition> &lookup() const { return m_lookup; }
    const FlowEndpoints &flowEndpoints() const { return m_flowEndpoints; }
    DataInterpolationMode interpolationMode() const { return m_interpolationMode; }
    const DataSeries &rawSeries() const { return m_rawSeries; }

private:
    friend class MacroExpander;
    friend class ExpandedFormulaOptimizer;

    EntityId m_id = 0;
    ElementKind m_kind = ElementKind::Variable;
    QString m_displayName;
    QString m_nameKey;
    QString m_unit;
    Formula m_formula;
    Formula m_initialFormula;
    std::vector<ArrayElementFormula> m_elementEquations;
    std::optional<LookupDefinition> m_lookup;
    FlowEndpoints m_flowEndpoints;
    DataInterpolationMode m_interpolationMode = DataInterpolationMode::Interpolate;
    DataSeries m_rawSeries;
};

class ExpandedModel
{
public:
    const ExpandedVariable *find(EntityId id) const;
    const ExpandedVariable *findByName(const QString &nameKey) const;
    const Dimension *findDimension(const QString &nameKey) const;
    const std::vector<ExpandedVariable> &variables() const { return m_variables; }
    const QVector<Dimension> &dimensions() const { return m_dimensions; }

private:
    friend class MacroExpander;
    friend class ExpandedFormulaOptimizer;

    ExpandedVariable *find(EntityId id);
    void reindex();

    std::vector<ExpandedVariable> m_variables;
    QVector<Dimension> m_dimensions;
    QHash<EntityId, int> m_idIndex;
    QHash<QString, int> m_nameIndex;
};

struct MacroExpansionResult {
    std::optional<ExpandedModel> model;
    QVector<ModelIssue> issues;
};

MacroExpansionResult expandSimulationModel(const Document &document);

} // namespace qds::core

#pragma once

#include <core/MacroExpansion.h>
#include <core/formula/Evaluation.h>

#include <QHash>
#include <QSet>
#include <QStringList>

namespace qds::test {

inline core::EvaluationResult evaluateExpanded(const core::ExpandedModel &model, core::EntityId id,
    const core::EvaluationContext &context = {})
{
    using namespace core;
    const ExpandedVariable *output = model.find(id);
    if (!output)
        return {std::nullopt, "Unknown expanded variable", {}};
    EvaluationContext actual = context.derive();
    actual.readDimension = [&model](const QString &name) { return model.findDimension(name); };
    const VariableReader externalReader = actual.readVariable;
    QSet<QString> active;
    QHash<QString, Value> cache;
    VariableReader reader;
    reader = [&](const QString &name) -> std::optional<Value> {
        if (externalReader) {
            if (std::optional<Value> value = externalReader(name))
                return value;
        }
        const auto cached = cache.constFind(name);
        if (cached != cache.constEnd())
            return cached.value();
        const ExpandedVariable *variable = model.findByName(name);
        if (!variable || !variable->formula().root() || active.contains(name))
            return std::nullopt;
        active.insert(name);
        EvaluationResult result = evaluateFormula(variable->formula().root(), actual);
        active.remove(name);
        if (result.value)
            cache.insert(name, *result.value);
        return result.value;
    };
    actual.readVariable = reader;
    return evaluateFormula(output->formula().root(), actual);
}

inline core::EvaluationResult evaluateExpanded(const core::Document &document, core::EntityId id,
    const core::EvaluationContext &context = {})
{
    using namespace core;
    MacroExpansionResult expanded = expandSimulationModel(document);
    if (!expanded.model) {
        QStringList messages;
        for (const ModelIssue &issue : expanded.issues)
            messages.push_back(issue.message);
        return {std::nullopt, messages.join("; "),
            expanded.issues.isEmpty() ? SourceSpan {} : expanded.issues.front().span};
    }
    return evaluateExpanded(*expanded.model, id, context);
}

} // namespace qds::test

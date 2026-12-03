#include <io/DatFile.h>

#include <core/Identifier.h>

#include "TextIO.h"

#include <QFile>
#include <QRegularExpression>

using namespace qds::core;

namespace qds::io {
namespace {

bool numericToken(const QString &text)
{
    static const QRegularExpression pattern(QStringLiteral("^[+-]?(?:[0-9]+(?:\\.[0-9]*)?|\\.[0-9]+)(?:[eE][+-]?[0-9]+)?$"));
    return pattern.match(text).hasMatch();
}

class DatParser
{
public:
    DatParser(const QString &text, const ExternalDataLoadContext &context)
        : m_text(text)
        , m_context(context)
    {
    }

    DatImportResult run()
    {
        int begin = 0;
        while (begin <= m_text.size() && !m_failed && !cancelled()) {
            int end = m_text.indexOf(QChar('\n'), begin);
            if (end < 0)
                end = m_text.size();
            QString line = m_text.mid(begin, end - begin);
            if (line.endsWith(QChar('\r')))
                line.chop(1);
            processLine(line, {begin, end});
            if (end == m_text.size())
                break;
            begin = end + 1;
        }
        if (cancelled()) {
            m_result.series.clear();
            m_result.names.clear();
            return std::move(m_result);
        }
        if (!m_failed)
            finish();
        if (m_failed)
            m_result.series.clear();
        return std::move(m_result);
    }

private:
    bool cancelled()
    {
        if (detail::cancellationRequested(m_context))
            m_result.cancelled = true;
        return m_result.cancelled;
    }

    bool fail(const QString &message, const QString &code, SourceSpan span)
    {
        m_result.issues.push_back({0, IssueSeverity::Error, message, code, span});
        m_failed = true;
        return false;
    }

    bool addSample(const QString &timeText, const QString &valueText, SourceSpan span)
    {
        if (m_current.isEmpty())
            return fail("DAT data appears before a variable name", "missing-dat-variable", span);
        bool validTime = false;
        const double time = timeText.toDouble(&validTime);
        if (!validTime)
            return fail("Invalid DAT time: " + timeText, "invalid-dat-time", span);
        double value = 0.0;
        if (valueText.compare(QStringLiteral(":NA:"), Qt::CaseInsensitive) == 0) {
            value = missingValue();
        } else {
            bool validValue = false;
            value = valueText.toDouble(&validValue);
            if (!validValue)
                return fail("Invalid DAT value: " + valueText, "invalid-dat-value", span);
        }
        m_times[m_current].push_back(time);
        m_values[m_current].push_back(value);
        return true;
    }

    bool dataLine(const QString &line, SourceSpan span)
    {
        const QStringList fields = line.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
        if (fields.size() < 2)
            return fail("DAT sample requires time and value", "invalid-dat-sample", span);
        return addSample(fields[0], fields[1], span);
    }

    bool variableLine(const QString &line, SourceSpan span)
    {
        QString header = line;
        const int comment = header.indexOf(QChar('/'));
        if (comment >= 0)
            header.truncate(comment);
        QString sample;
        const int relational = header.indexOf(QChar('|'));
        if (relational >= 0) {
            sample = header.mid(relational + 1).trimmed();
            header.truncate(relational);
        }
        const QString displayName = header.trimmed();
        if (displayName.isEmpty())
            return fail("DAT variable name cannot be empty", "missing-dat-variable", span);
        if (displayName.contains(QChar('<')) || displayName.contains(QChar('>')))
            return fail("DAT Time Base mapping is not supported", "unsupported-dat-time-base", span);
        if (displayName.contains(QChar('[')) || displayName.contains(QChar(']')))
            return fail("DAT array variables are not supported", "unsupported-dat-array", span);
        m_current = normalizeIdentifier(displayName);
        if (m_current.isEmpty())
            return fail("DAT variable name cannot be empty", "missing-dat-variable", span);
        if (!m_result.names.contains(m_current))
            m_result.names.push_back(m_current);
        ++m_result.variableBlocks;
        if (!sample.isEmpty())
            return dataLine(sample, span);
        return true;
    }

    void processLine(const QString &line, SourceSpan span)
    {
        const QString trimmed = line.trimmed();
        if (trimmed.isEmpty() || trimmed.startsWith(QChar('/')))
            return;
        const int separator = trimmed.indexOf(QRegularExpression(QStringLiteral("\\s")));
        const QString first = separator < 0 ? trimmed : trimmed.left(separator);
        if (numericToken(first)) {
            dataLine(trimmed, span);
            return;
        }
        variableLine(trimmed, span);
    }

    void finish()
    {
        for (const QString &name : m_result.names) {
            auto series = DataSeries::create(m_times.value(name), m_values.value(name));
            if (!series) {
                fail("DAT times must be finite and strictly increasing for variable: " + name,
                    "invalid-dat-time", {});
                return;
            }
            m_result.series.insert(name, std::move(*series));
        }
    }

    const QString &m_text;
    const ExternalDataLoadContext &m_context;
    DatImportResult m_result;
    QString m_current;
    QHash<QString, QVector<double>> m_times;
    QHash<QString, QVector<Value>> m_values;
    bool m_failed = false;
};

} // namespace

DatImportResult importDatText(const QString &text, const ExternalDataLoadContext &context)
{
    return DatParser(text, context).run();
}

DatImportResult importDatFile(const QString &path, const ExternalDataLoadContext &context)
{
    DatImportResult result;
    if (detail::cancellationRequested(context)) {
        result.cancelled = true;
        return result;
    }
    QFile file(path);
    result.fileReads = 1;
    if (!file.open(QIODevice::ReadOnly)) {
        result.issues.push_back({0, IssueSeverity::Error,
            QStringLiteral("Cannot open DAT file '%1': %2").arg(path, file.errorString()), "dat-open", {}});
        return result;
    }
    const QByteArray bytes = file.readAll();
    if (file.error() != QFileDevice::NoError) {
        result.issues.push_back({0, IssueSeverity::Error,
            QStringLiteral("Cannot read DAT file '%1': %2").arg(path, file.errorString()), "dat-read", {}});
        return result;
    }
    if (detail::cancellationRequested(context)) {
        result.cancelled = true;
        return result;
    }
    const auto text = detail::decodeUtf8(bytes);
    if (!text) {
        result.issues.push_back({0, IssueSeverity::Error,
            QStringLiteral("DAT file is not valid UTF-8: %1").arg(path), "dat-encoding", {}});
        return result;
    }
    result = importDatText(*text, context);
    result.fileReads = 1;
    return result;
}

} // namespace qds::io

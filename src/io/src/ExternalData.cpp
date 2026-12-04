#include <io/ExternalData.h>

#include <core/ArrayStorage.h>

#include "TextIO.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <limits>
#include <numeric>
#include <optional>

using namespace qds::core;

namespace qds::io {
namespace {

struct DelimitedTable {
    QVector<QStringList> rows;
};

struct CellReference {
    int row = -1;
    int column = -1;
};

bool isCancelled(const ExternalDataLoadContext &context)
{
    return detail::cancellationRequested(context);
}

QString cellText(const DelimitedTable &table, int row, int column)
{
    return row >= 0 && row < table.rows.size() && column >= 0 && column < table.rows[row].size()
        ? table.rows[row][column] : QString();
}

std::optional<int> columnIndex(const QString &text)
{
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty())
        return std::nullopt;
    int result = 0;
    for (const QChar c : trimmed) {
        if (c < QChar('A') || c > QChar('Z'))
            return std::nullopt;
        result = result * 26 + c.unicode() - QChar('A').unicode() + 1;
    }
    return result - 1;
}

std::optional<int> rowIndex(const QString &text)
{
    bool numeric = false;
    const int row = text.trimmed().toInt(&numeric);
    return numeric && row > 0 ? std::optional<int>(row - 1) : std::nullopt;
}

std::optional<CellReference> cellReference(const QString &text)
{
    const QString trimmed = text.trimmed();
    int split = 0;
    while (split < trimmed.size() && trimmed[split].isLetter())
        ++split;
    if (split == 0 || split == trimmed.size())
        return std::nullopt;
    const auto column = columnIndex(trimmed.left(split).toUpper());
    const auto row = rowIndex(trimmed.mid(split));
    if (!column || !row)
        return std::nullopt;
    return CellReference {*row, *column};
}

bool numericCell(const QString &text, double &value)
{
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty())
        return false;
    bool valid = false;
    value = trimmed.toDouble(&valid);
    return valid;
}

std::optional<DelimitedTable> parseDelimited(const QString &text, QChar delimiter,
    const ExternalDataLoadContext &context, QString &error)
{
    DelimitedTable table;
    QStringList row;
    QString field;
    bool quoted = false;
    bool closedQuote = false;
    bool fieldStarted = false;
    for (int position = 0; position < text.size(); ++position) {
        if (isCancelled(context)) {
            error.clear();
            return std::nullopt;
        }
        const QChar c = text[position];
        if (quoted) {
            if (c == QChar('"')) {
                if (position + 1 < text.size() && text[position + 1] == QChar('"')) {
                    field.push_back(QChar('"'));
                    ++position;
                } else {
                    quoted = false;
                    closedQuote = true;
                }
            } else {
                field.push_back(c);
            }
            continue;
        }
        if (closedQuote && c != delimiter && c != QChar('\r') && c != QChar('\n')) {
            error = QStringLiteral("Unexpected characters after a quoted field at character %1").arg(position + 1);
            return std::nullopt;
        }
        if (c == delimiter) {
            row.push_back(field);
            field.clear();
            fieldStarted = false;
            closedQuote = false;
            continue;
        }
        if (c == QChar('\r') || c == QChar('\n')) {
            if (c == QChar('\r') && position + 1 < text.size() && text[position + 1] == QChar('\n'))
                ++position;
            row.push_back(field);
            table.rows.push_back(row);
            row.clear();
            field.clear();
            fieldStarted = false;
            closedQuote = false;
            continue;
        }
        if (c == QChar('"') && !fieldStarted) {
            quoted = true;
            fieldStarted = true;
            continue;
        }
        if (c == QChar('"')) {
            error = QStringLiteral("Unexpected quote in an unquoted field at character %1").arg(position + 1);
            return std::nullopt;
        }
        field.push_back(c);
        fieldStarted = true;
    }
    if (quoted) {
        error = QStringLiteral("Unterminated quoted field");
        return std::nullopt;
    }
    if (fieldStarted || closedQuote || !row.isEmpty() || !table.rows.isEmpty()) {
        row.push_back(field);
        table.rows.push_back(row);
    }
    return table;
}

class ExternalLoader
{
public:
    ExternalLoader(const Document &document, const ExternalDataLoadContext &context)
        : m_document(document)
        , m_context(context)
    {
    }

    ExternalDataLoadResult run()
    {
        for (const ModelElement &element : m_document.model().elements()) {
            if (element.kind() != ElementKind::Data || !element.formula().root())
                continue;
            const FormulaNode *root = element.formula().root();
            if (root->kind() != FormulaNodeKind::Call)
                continue;
            const CallNode &call = static_cast<const CallNode &>(*root);
            const FunctionSignature *signature = findFunctionSignature(call.nameKey());
            if (!signature || !isExternalDataFunction(signature->id))
                continue;
            load(call, *signature, element);
            if (m_result.cancelled)
                break;
        }
        return std::move(m_result);
    }

private:
    bool cancelled()
    {
        if (isCancelled(m_context))
            m_result.cancelled = true;
        return m_result.cancelled;
    }

    void addIssue(EntityId owner, const QString &message, const QString &code, SourceSpan span = {})
    {
        m_result.issues.push_back({owner, IssueSeverity::Error, message, code, span});
    }

    std::optional<QString> path(const QString &source, EntityId owner, SourceSpan span)
    {
        if (source.isEmpty()) {
            addIssue(owner, "External Data filename cannot be empty", "invalid-external-path", span);
            return std::nullopt;
        }
        if (QDir::isRelativePath(source) && m_context.baseDirectory.isEmpty()) {
            addIssue(owner, "A relative external Data path requires the model directory", "missing-external-base", span);
            return std::nullopt;
        }
        const QString resolved = QDir::isRelativePath(source)
            ? QDir(m_context.baseDirectory).absoluteFilePath(source) : source;
        return QDir::cleanPath(QFileInfo(resolved).absoluteFilePath());
    }

    std::optional<QByteArray> readFile(const QString &path, EntityId owner, SourceSpan span)
    {
        const auto found = m_files.constFind(path);
        if (found != m_files.constEnd())
            return *found;
        if (m_fileErrors.contains(path))
            return std::nullopt;
        if (cancelled())
            return std::nullopt;
        QFile file(path);
        ++m_result.fileReads;
        if (!file.open(QIODevice::ReadOnly)) {
            const QString message = QStringLiteral("Cannot open external Data file '%1': %2").arg(path, file.errorString());
            m_fileErrors.insert(path, message);
            addIssue(owner, message, "external-data-open", span);
            return std::nullopt;
        }
        const QByteArray bytes = file.readAll();
        if (file.error() != QFileDevice::NoError) {
            const QString message = QStringLiteral("Cannot read external Data file '%1': %2").arg(path, file.errorString());
            m_fileErrors.insert(path, message);
            addIssue(owner, message, "external-data-read", span);
            return std::nullopt;
        }
        if (cancelled())
            return std::nullopt;
        m_files.insert(path, bytes);
        return bytes;
    }

    std::optional<DelimitedTable> table(const QString &path, const QString &delimiterText,
        EntityId owner, SourceSpan span)
    {
        QChar delimiter = QChar('\t');
        if (delimiterText.isEmpty()) {
            if (QFileInfo(path).suffix().compare(QStringLiteral("csv"), Qt::CaseInsensitive) == 0)
                delimiter = QChar(',');
        } else {
            if (delimiterText.size() != 1) {
                addIssue(owner, "Text Data delimiter must be one character", "invalid-external-delimiter", span);
                return std::nullopt;
            }
            delimiter = delimiterText[0];
        }
        const auto bytes = readFile(path, owner, span);
        if (!bytes)
            return std::nullopt;
        const QString key = path + QChar('\0') + delimiter;
        const auto found = m_tables.constFind(key);
        if (found != m_tables.constEnd())
            return *found;
        if (m_tableErrors.contains(key)) {
            addIssue(owner, m_tableErrors.value(key), "external-data-parse", span);
            return std::nullopt;
        }
        if (cancelled())
            return std::nullopt;
        const auto decoded = detail::decodeUtf8(*bytes);
        if (!decoded) {
            const QString message = QStringLiteral("External Data file is not valid UTF-8: %1").arg(path);
            m_tableErrors.insert(key, message);
            addIssue(owner, message, "external-data-encoding", span);
            return std::nullopt;
        }
        ++m_result.fileParses;
        QString error;
        auto parsed = parseDelimited(*decoded, delimiter, m_context, error);
        if (!parsed) {
            if (cancelled())
                return std::nullopt;
            const QString message = QStringLiteral("Cannot parse external Data file '%1': %2").arg(path, error);
            m_tableErrors.insert(key, message);
            addIssue(owner, message, "external-data-parse", span);
            return std::nullopt;
        }
        m_tables.insert(key, std::move(*parsed));
        return m_tables.value(key);
    }

    bool directCellValue(const DelimitedTable &sourceTable, int row, int column, const ModelElement &owner,
        SourceSpan span, double &value)
    {
        const QString text = cellText(sourceTable, row, column).trimmed();
        if (text.isEmpty() || text.compare(QStringLiteral(":NA:"), Qt::CaseInsensitive) == 0) {
            value = missingValue();
            return true;
        }
        bool valid = false;
        value = text.toDouble(&valid);
        if (!valid) {
            addIssue(owner.id(), QStringLiteral("Invalid Data value at row %1, column %2")
                .arg(row + 1).arg(column + 1), "invalid-external-value", span);
            return false;
        }
        return true;
    }

    std::optional<DataSeries> directData(const CallNode &call, const ModelElement &owner)
    {
        QStringList arguments;
        for (std::size_t position = 0; position < call.argumentCount(); ++position) {
            const FormulaNode *node = call.argument(position);
            if (!node || node->kind() != FormulaNodeKind::StringLiteral) {
                addIssue(owner.id(), "GET DIRECT DATA requires four string literals", "invalid-external-arguments",
                    node ? node->span() : call.span());
                return std::nullopt;
            }
            arguments.push_back(static_cast<const StringLiteralNode *>(node)->value());
        }
        const auto sourcePath = path(arguments[0], owner.id(), call.argument(0)->span());
        if (!sourcePath)
            return std::nullopt;
        const QString suffix = QFileInfo(*sourcePath).suffix();
        if (suffix.compare(QStringLiteral("xls"), Qt::CaseInsensitive) == 0
            || suffix.compare(QStringLiteral("xlsx"), Qt::CaseInsensitive) == 0) {
            addIssue(owner.id(), "Excel external Data is not supported", "unsupported-external-format", call.span());
            return std::nullopt;
        }
        const auto sourceTable = table(*sourcePath, arguments[1], owner.id(), call.argument(1)->span());
        if (!sourceTable)
            return std::nullopt;
        const auto firstCell = cellReference(arguments[3]);
        if (!firstCell) {
            addIssue(owner.id(), "Invalid first Data cell: " + arguments[3], "invalid-external-cell",
                call.argument(3)->span());
            return std::nullopt;
        }
        const QString axis = arguments[2].trimmed();
        const auto horizontal = rowIndex(axis);
        const auto vertical = columnIndex(axis.toUpper());
        if (horizontal.has_value() == vertical.has_value()) {
            addIssue(owner.id(), "Time axis must be a row number or column letter", "invalid-external-axis",
                call.argument(2)->span());
            return std::nullopt;
        }
        QVector<std::size_t> shape;
        for (const QString &name : owner.dimensions()) {
            const Dimension *dimension = m_document.findDimension(name);
            if (!dimension || dimension->elements.isEmpty()) {
                addIssue(owner.id(), "External Data has an invalid array dimension", "invalid-external-data-array",
                    call.span());
                return std::nullopt;
            }
            shape.push_back(dimension->elements.size());
        }
        const std::size_t elementCount = ArrayStorage::elementCount(shape);
        if (elementCount > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
            addIssue(owner.id(), "External Data array is too large", "invalid-external-data-array", call.span());
            return std::nullopt;
        }
        const int valuesPerTime = static_cast<int>(elementCount);
        QVector<double> times;
        QVector<Value> values;
        const int columns = std::accumulate(sourceTable->rows.begin(), sourceTable->rows.end(), 0,
            [](int size, const QStringList &row) { return qMax(size, row.size()); });
        const int end = horizontal ? columns : sourceTable->rows.size();
        for (int offset = 0; offset < end; ++offset) {
            if (cancelled())
                return std::nullopt;
            const int timeColumn = horizontal ? firstCell->column + offset : *vertical;
            const int timeRow = horizontal ? *horizontal : firstCell->row + offset;
            double time = 0.0;
            if (!numericCell(cellText(*sourceTable, timeRow, timeColumn), time))
                continue;
            QVector<double> arrayValues;
            if (!owner.dimensions().isEmpty())
                arrayValues.reserve(valuesPerTime);
            for (int element = 0; element < valuesPerTime; ++element) {
                if (!owner.dimensions().isEmpty() && cancelled())
                    return std::nullopt;
                const int row = horizontal ? firstCell->row + element : firstCell->row + offset;
                const int column = horizontal ? firstCell->column + offset : firstCell->column + element;
                double value = 0.0;
                if (!directCellValue(*sourceTable, row, column, owner, call.argument(3)->span(), value))
                    return std::nullopt;
                if (owner.dimensions().isEmpty()) {
                    times.push_back(time);
                    values.push_back(value);
                } else {
                    arrayValues.push_back(value);
                }
            }
            if (!owner.dimensions().isEmpty()) {
                times.push_back(time);
                values.push_back(ArrayValue {owner.dimensions(), shape, std::move(arrayValues)});
            }
        }
        auto series = DataSeries::create(std::move(times), std::move(values));
        if (!series) {
            addIssue(owner.id(), "External Data times must be finite and strictly increasing",
                "invalid-external-time", call.argument(2)->span());
            return std::nullopt;
        }
        return series;
    }

    void load(const CallNode &call, const FunctionSignature &signature, const ModelElement &owner)
    {
        if (call.argumentCount() != 4 || call.outputCount() != 0) {
            addIssue(owner.id(), "External Data function requires four inputs and no outputs",
                "invalid-external-arguments", call.span());
            return;
        }
        if (signature.id == FunctionId::GetVdfData) {
            addIssue(owner.id(), "VDF external Data is not supported", "unsupported-vdf-data", call.span());
            return;
        }
        auto series = directData(call, owner);
        if (series)
            m_result.series.insert(owner.id(), std::move(*series));
    }

    const Document &m_document;
    const ExternalDataLoadContext &m_context;
    ExternalDataLoadResult m_result;
    QHash<QString, QByteArray> m_files;
    QHash<QString, QString> m_fileErrors;
    QHash<QString, DelimitedTable> m_tables;
    QHash<QString, QString> m_tableErrors;
};

} // namespace

ExternalDataLoadResult loadExternalData(const Document &document, const ExternalDataLoadContext &context)
{
    return ExternalLoader(document, context).run();
}

SimulationCompileResult compileSimulationWithExternalData(const Document &document,
    const ExternalDataLoadContext &context, quint64 compilationRevision)
{
    ExternalDataLoadResult loaded = loadExternalData(document, context);
    if (loaded.cancelled) {
        SimulationCompileResult result;
        result.cancelled = true;
        return result;
    }
    if (!loaded.issues.isEmpty()) {
        SimulationCompileResult result;
        result.issues = std::move(loaded.issues);
        return result;
    }
    return qds::core::compileSimulation(document, compilationRevision, &loaded.series);
}

} // namespace qds::io

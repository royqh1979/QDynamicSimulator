#include "ConstantsTable.h"

#include "DocumentController.h"
#include "NumericSpinBox.h"

#include <QHeaderView>

#include <algorithm>

using namespace qds::core;

ConstantsTable::ConstantsTable(DocumentController *controller, QWidget *parent)
    : QTableWidget(parent)
    , m_controller(controller)
{
    setObjectName(QStringLiteral("constantsTable"));
    setColumnCount(2);
    setHorizontalHeaderLabels({tr("Name"), tr("Value")});
    horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    verticalHeader()->hide();
    setSelectionBehavior(QAbstractItemView::SelectRows);
    setSelectionMode(QAbstractItemView::SingleSelection);
    connect(this, &QTableWidget::currentCellChanged, this, [this](int row, int, int, int) {
        QTableWidgetItem *item = this->item(row, 0);
        if (item && !m_updating)
            emit variableSelected(item->data(Qt::UserRole).toULongLong());
    });
    if (m_controller) {
        connect(m_controller, &DocumentController::documentChanged, this, &ConstantsTable::refresh);
        connect(m_controller, &QObject::destroyed, this, [this]() { refresh(); });
    }
    refresh();
}

void ConstantsTable::selectVariable(EntityId id)
{
    for (int row = 0; row < rowCount(); ++row) {
        QTableWidgetItem *name = item(row, 0);
        if (name && name->data(Qt::UserRole).toULongLong() == id) {
            setCurrentCell(row, 0);
            return;
        }
    }
    return;
}

void ConstantsTable::refresh(const ChangeNotification &notification)
{
    Q_UNUSED(notification)
    m_updating = true;
    const EntityId selected = currentItem() ? currentItem()->data(Qt::UserRole).toULongLong() : 0;
    setRowCount(0);
    QVector<const ModelElement *> entries;
    if (m_controller) {
        for (const ModelElement &element : m_controller->document().model().elements()) {
            if (m_controller->document().isScalarLiteralVariable(element.id()))
                entries.push_back(&element);
        }
    }
    std::sort(entries.begin(), entries.end(), [](const ModelElement *left, const ModelElement *right) {
        const int order = QString::localeAwareCompare(left->displayName(), right->displayName());
        return order != 0 ? order < 0 : left->nameKey() < right->nameKey();
    });
    setRowCount(entries.size());
    for (int row = 0; row < entries.size(); ++row) {
        const ModelElement *element = entries[row];
        auto *name = new QTableWidgetItem(element->displayName());
        name->setData(Qt::UserRole, static_cast<qulonglong>(element->id()));
        name->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        setItem(row, 0, name);
        auto *value = new NumericSpinBox(this);
        value->setObjectName(QStringLiteral("constantValue"));
        value->setRange(-1.0e12, 1.0e12);
        value->setDecimals(12);
        value->setValue(numericLiteralValue(element->formula()).value_or(0.0));
        setCellWidget(row, 1, value);
        connect(value, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this,
            [this, row](double number) { valueChanged(row, number); });
        if (element->id() == selected)
            setCurrentCell(row, 0);
    }
    m_updating = false;
}

void ConstantsTable::valueChanged(int row, double value)
{
    if (m_updating || !m_controller)
        return;
    QTableWidgetItem *name = item(row, 0);
    if (name)
        m_controller->setScalarLiteralValue(name->data(Qt::UserRole).toULongLong(), value);
}

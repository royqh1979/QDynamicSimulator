#include "ModelPanel.h"

#include "DocumentController.h"

#include <QLineEdit>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>

using namespace qds::core;

ModelPanel::ModelPanel(DocumentController *controller, QWidget *parent)
    : QWidget(parent)
    , m_controller(controller)
    , m_filterEdit(new QLineEdit(this))
    , m_tree(new QTreeWidget(this))
{
    setObjectName(QStringLiteral("modelPanel"));
    m_filterEdit->setObjectName(QStringLiteral("modelFilter"));
    m_filterEdit->setPlaceholderText(tr("Search elements"));
    m_tree->setObjectName(QStringLiteral("modelTree"));
    m_tree->setHeaderLabel(tr("Name"));
    m_tree->setUniformRowHeights(true);
    m_tree->setSortingEnabled(false);
    QVBoxLayout *layout = new QVBoxLayout(this);
    layout->addWidget(m_filterEdit);
    layout->addWidget(m_tree);
    connect(m_filterEdit, &QLineEdit::textChanged, this, &ModelPanel::applyFilter);
    connect(m_tree, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem *item, QTreeWidgetItem *) {
        selectItem(item);
    });
    connect(m_tree, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem *item, int) {
        activateItem(item);
    });
    if (m_controller) {
        connect(m_controller, &DocumentController::documentChanged, this, &ModelPanel::refresh);
        connect(m_controller, &QObject::destroyed, this, &ModelPanel::refresh);
    }
    refresh();
}

QString ModelPanel::categoryName(ElementKind kind) const
{
    switch (kind) {
    case ElementKind::Stock:
        return tr("Stocks");
    case ElementKind::Variable:
        return tr("Variables");
    case ElementKind::Lookup:
        return tr("Lookups");
    case ElementKind::Data:
        return tr("Data");
    case ElementKind::Flow:
        return tr("Flows");
    case ElementKind::Connector:
        return tr("Arrows");
    case ElementKind::Cloud:
        return tr("Clouds");
    case ElementKind::Comment:
        return tr("Comments");
    }
    return tr("Other");
}

QString ModelPanel::elementText(const DocumentElement &element) const
{
    if (const auto *model = dynamic_cast<const ModelElement *>(&element))
        return model->displayName();
    if (const auto *comment = dynamic_cast<const Comment *>(&element)) {
        if (!comment->content().isEmpty())
            return comment->content();
        return tr("Comment %1").arg(element.id());
    }
    return tr("%1 %2").arg(categoryName(element.kind())).arg(element.id());
}

void ModelPanel::selectItem(QTreeWidgetItem *item)
{
    if (!item || !(item->flags() & Qt::ItemIsSelectable))
        return;
    const qulonglong id = item->data(0, Qt::UserRole).toULongLong();
    if (id != 0)
        emit elementSelected(static_cast<EntityId>(id));
}

void ModelPanel::activateItem(QTreeWidgetItem *item)
{
    if (!item || !(item->flags() & Qt::ItemIsSelectable))
        return;
    const qulonglong id = item->data(0, Qt::UserRole).toULongLong();
    if (id != 0)
        emit elementActivated(static_cast<EntityId>(id));
}

void ModelPanel::refresh()
{
    if (!m_controller) {
        m_entries.clear();
        m_categories.clear();
        m_tree->clear();
        return;
    }
    const ElementKind categories[] = {
        ElementKind::Stock, ElementKind::Variable, ElementKind::Lookup, ElementKind::Data,
        ElementKind::Flow, ElementKind::Connector, ElementKind::Cloud, ElementKind::Comment};
    m_tree->setUpdatesEnabled(false);
    for (auto it = m_entries.begin(); it != m_entries.end();) {
        if (m_controller->document().find(it.key())) {
            ++it;
            continue;
        }
        delete it.value();
        it = m_entries.erase(it);
    }
    for (int categoryRank = 0; categoryRank < 8; ++categoryRank) {
        const ElementKind kind = categories[categoryRank];
        QVector<QPair<QString, EntityId>> entries;
        for (const DocumentElement &element : m_controller->document().elements()) {
            if (element.kind() == kind)
                entries.push_back({elementText(element), element.id()});
        }
        std::sort(entries.begin(), entries.end(), [](const auto &left, const auto &right) {
            const int folded = QString::compare(left.first, right.first, Qt::CaseInsensitive);
            if (folded != 0)
                return folded < 0;
            const int exact = QString::compare(left.first, right.first, Qt::CaseSensitive);
            return exact != 0 ? exact < 0 : left.second < right.second;
        });
        QTreeWidgetItem *category = m_categories.value(kind, nullptr);
        if (entries.isEmpty()) {
            if (category)
                category->setHidden(true);
            continue;
        }
        if (!category) {
            category = new QTreeWidgetItem;
            category->setFlags(Qt::ItemIsEnabled);
            category->setData(0, Qt::UserRole + 1, categoryRank);
            m_categories.insert(kind, category);
            int insertion = m_tree->topLevelItemCount();
            for (int index = 0; index < m_tree->topLevelItemCount(); ++index) {
                if (m_tree->topLevelItem(index)->data(0, Qt::UserRole + 1).toInt() > categoryRank) {
                    insertion = index;
                    break;
                }
            }
            m_tree->insertTopLevelItem(insertion, category);
        }
        const QString title = tr("%1 (%2)").arg(categoryName(kind)).arg(entries.size());
        if (category->text(0) != title)
            category->setText(0, title);
        for (int position = 0; position < entries.size(); ++position) {
            const auto &entry = entries[position];
            QTreeWidgetItem *item = m_entries.value(entry.second, nullptr);
            if (!item) {
                item = new QTreeWidgetItem;
                item->setData(0, Qt::UserRole, static_cast<qulonglong>(entry.second));
                m_entries.insert(entry.second, item);
            }
            if (item->text(0) != entry.first)
                item->setText(0, entry.first);
            if (item->parent() != category) {
                if (item->parent())
                    item->parent()->removeChild(item);
                category->insertChild(position, item);
            } else if (category->indexOfChild(item) != position) {
                category->removeChild(item);
                category->insertChild(position, item);
            }
        }
    }
    m_tree->expandAll();
    applyFilter();
    m_tree->setUpdatesEnabled(true);
    m_tree->viewport()->update();
}

void ModelPanel::applyFilter()
{
    const QString filter = m_filterEdit->text().trimmed();
    for (int categoryIndex = 0; categoryIndex < m_tree->topLevelItemCount(); ++categoryIndex) {
        QTreeWidgetItem *category = m_tree->topLevelItem(categoryIndex);
        int visibleCount = 0;
        for (int itemIndex = 0; itemIndex < category->childCount(); ++itemIndex) {
            QTreeWidgetItem *item = category->child(itemIndex);
            const bool visible = filter.isEmpty() || item->text(0).contains(filter, Qt::CaseInsensitive);
            if (item->isHidden() == visible)
                item->setHidden(!visible);
            visibleCount += visible ? 1 : 0;
        }
        const bool hidden = visibleCount == 0;
        if (category->isHidden() != hidden)
            category->setHidden(hidden);
    }
}

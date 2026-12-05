#pragma once

#include <core/Document.h>

#include <QHash>
#include <QMap>
#include <QPointer>
#include <QWidget>

class DocumentController;
class QLineEdit;
class QTreeWidget;
class QTreeWidgetItem;

class ModelPanel : public QWidget
{
    Q_OBJECT

public:
    explicit ModelPanel(DocumentController *controller, QWidget *parent = nullptr);
    void refresh();
    void applyFilter();

signals:
    void elementSelected(qds::core::EntityId id);
    void elementActivated(qds::core::EntityId id);

private:
    QString categoryName(qds::core::ElementKind kind) const;
    QString elementText(const qds::core::DocumentElement &element) const;
    void selectItem(QTreeWidgetItem *item);
    void activateItem(QTreeWidgetItem *item);

    QPointer<DocumentController> m_controller;
    QLineEdit *m_filterEdit;
    QTreeWidget *m_tree;
    QMap<qds::core::ElementKind, QTreeWidgetItem *> m_categories;
    QHash<qds::core::EntityId, QTreeWidgetItem *> m_entries;
};

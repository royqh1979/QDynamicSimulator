#pragma once

#include <core/ChangeSet.h>
#include <core/Document.h>

#include <QPointer>
#include <QTableWidget>

class DocumentController;

class ConstantsTable : public QTableWidget
{
    Q_OBJECT

public:
    explicit ConstantsTable(DocumentController *controller, QWidget *parent = nullptr);
    void selectVariable(qds::core::EntityId id);

signals:
    void variableSelected(qds::core::EntityId id);

private:
    void refresh(const qds::core::ChangeNotification &notification = {});
    void valueChanged(int row, double value);

    QPointer<DocumentController> m_controller;
    bool m_updating = false;
};

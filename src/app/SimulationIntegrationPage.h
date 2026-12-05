#pragma once

#include "SettingsDialog.h"

#include <QPointer>

class DocumentController;
class QComboBox;

class SimulationIntegrationPage : public SettingsPage
{
    Q_OBJECT

public:
    explicit SimulationIntegrationPage(DocumentController *controller, QWidget *parent = nullptr);

    void load() override;
    bool apply() override;

private:
    QPointer<DocumentController> m_controller;
    QComboBox *m_method;
};

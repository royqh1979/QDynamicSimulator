#include "SimulationIntegrationPage.h"

#include "DocumentController.h"

#include <QComboBox>
#include <QFormLayout>
#include <QVBoxLayout>

using namespace qds::core;

SimulationIntegrationPage::SimulationIntegrationPage(DocumentController *controller, QWidget *parent)
    : SettingsPage(tr("Integration Method"), QIcon(QStringLiteral(":/icons/simulation-settings.svg")), parent)
    , m_controller(controller)
    , m_method(new QComboBox(this))
{
    setObjectName(QStringLiteral("integrationPage"));
    m_method->setObjectName(QStringLiteral("integrationMethod"));
    m_method->addItem(QStringLiteral("Euler"));
    m_method->addItem(QStringLiteral("RK4"));
    auto *form = new QFormLayout;
    form->addRow(tr("Integration method"), m_method);
    auto *layout = new QVBoxLayout(this);
    layout->addLayout(form);
    layout->addStretch(1);
    connect(m_method, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &SettingsPage::changed);
}

void SimulationIntegrationPage::load()
{
    if (!m_controller)
        return;
    const IntegrationMethod method = m_controller->document().simulationSettings().integrationMethod();
    m_method->setCurrentIndex(method == IntegrationMethod::RungeKutta4 ? 1 : 0);
}

bool SimulationIntegrationPage::apply()
{
    if (!m_controller)
        return false;
    const SimulationSettings current = m_controller->document().simulationSettings();
    const IntegrationMethod method = m_method->currentIndex() == 1
        ? IntegrationMethod::RungeKutta4 : IntegrationMethod::Euler;
    return m_controller->setSimulationSettings({current.startTime(), current.stopTime(), current.dt(),
        current.saveInterval(), method, current.timeUnit(), current.savePerTimeStep()});
}

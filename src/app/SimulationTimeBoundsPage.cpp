#include "SimulationTimeBoundsPage.h"

#include "DocumentController.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QLabel>
#include <QVBoxLayout>

using namespace qds::core;

namespace {

class TimeSpinBox : public QDoubleSpinBox
{
public:
    explicit TimeSpinBox(QWidget *parent)
        : QDoubleSpinBox(parent)
    {
    }

    QString textFromValue(double value) const override
    {
        QLocale locale = this->locale();
        locale.setNumberOptions(QLocale::OmitGroupSeparator);
        QString text = locale.toString(value, 'f', decimals());
        if (!text.contains(locale.decimalPoint()))
            return text;
        while (text.endsWith(QLatin1Char('0')))
            text.chop(1);
        if (text.endsWith(locale.decimalPoint()))
            text.chop(1);
        return text;
    }
};

QDoubleSpinBox *timeEditor(QWidget *parent, const QString &name, bool positive)
{
    auto *editor = new TimeSpinBox(parent);
    editor->setObjectName(name);
    editor->setDecimals(6);
    editor->setRange(positive ? 1e-6 : -1e12, 1e12);
    editor->setSingleStep(positive ? 0.1 : 1.0);
    editor->setKeyboardTracking(false);
    return editor;
}

} // namespace

SimulationTimeBoundsPage::SimulationTimeBoundsPage(DocumentController *controller, QWidget *parent)
    : SettingsPage(tr("Time Bounds"), QIcon(QStringLiteral(":/icons/simulation-settings.svg")), parent)
    , m_controller(controller)
    , m_startTime(timeEditor(this, QStringLiteral("startTime"), false))
    , m_stopTime(timeEditor(this, QStringLiteral("stopTime"), false))
    , m_dt(timeEditor(this, QStringLiteral("dt"), true))
    , m_saveInterval(timeEditor(this, QStringLiteral("saveInterval"), true))
    , m_savePerTimeStep(new QCheckBox(tr("Save results every time step"), this))
    , m_timeUnit(new QComboBox(this))
    , m_error(new QLabel(this))
{
    setObjectName(QStringLiteral("timeBoundsPage"));
    m_savePerTimeStep->setObjectName(QStringLiteral("savePerTimeStep"));
    m_timeUnit->setObjectName(QStringLiteral("timeUnit"));
    m_timeUnit->setEditable(true);
    m_timeUnit->addItems({QString(), QStringLiteral("Second"), QStringLiteral("Minute"), QStringLiteral("Hour"),
        QStringLiteral("Day"), QStringLiteral("Month"), QStringLiteral("Year")});
    m_error->setObjectName(QStringLiteral("settingsError"));
    m_error->setWordWrap(true);
    m_error->setStyleSheet(QStringLiteral("color: #b91c1c"));
    m_error->hide();

    auto *form = new QFormLayout;
    form->addRow(tr("Time unit"), m_timeUnit);
    form->addRow(tr("Start time"), m_startTime);
    form->addRow(tr("Stop time"), m_stopTime);
    form->addRow(tr("TIME STEP"), m_dt);
    form->addRow(m_savePerTimeStep);
    form->addRow(tr("SAVEPER"), m_saveInterval);
    auto *layout = new QVBoxLayout(this);
    layout->addLayout(form);
    layout->addWidget(m_error);
    layout->addStretch(1);

    connect(m_dt, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [this](double value) {
        if (m_savePerTimeStep->isChecked() || m_saveInterval->value() == m_previousDt)
            m_saveInterval->setValue(value);
        m_previousDt = value;
        m_error->hide();
        emit changed();
    });
    connect(m_savePerTimeStep, &QCheckBox::toggled, this, [this](bool checked) {
        m_saveInterval->setEnabled(!checked);
        if (checked)
            m_saveInterval->setValue(m_dt->value());
        m_error->hide();
        emit changed();
    });
    for (QDoubleSpinBox *editor : {m_startTime, m_stopTime, m_saveInterval}) {
        connect(editor, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [this]() {
            m_error->hide();
            emit changed();
        });
    }
    connect(m_timeUnit, &QComboBox::currentTextChanged, this, &SettingsPage::changed);
}

void SimulationTimeBoundsPage::load()
{
    if (!m_controller)
        return;
    const SimulationSettings settings = m_controller->document().simulationSettings();
    m_startTime->setValue(settings.startTime());
    m_stopTime->setValue(settings.stopTime());
    m_previousDt = settings.dt();
    m_dt->setValue(settings.dt());
    m_saveInterval->setValue(settings.saveInterval());
    m_savePerTimeStep->setChecked(settings.savePerTimeStep());
    m_saveInterval->setEnabled(!settings.savePerTimeStep());
    m_timeUnit->setCurrentText(settings.timeUnit());
    m_error->hide();
}

SimulationSettings SimulationTimeBoundsPage::settings() const
{
    const IntegrationMethod method = m_controller
        ? m_controller->document().simulationSettings().integrationMethod() : IntegrationMethod::Euler;
    const double saveInterval = m_savePerTimeStep->isChecked() ? m_dt->value() : m_saveInterval->value();
    return {m_startTime->value(), m_stopTime->value(), m_dt->value(), saveInterval,
        method, m_timeUnit->currentText(), m_savePerTimeStep->isChecked()};
}

bool SimulationTimeBoundsPage::apply()
{
    const SimulationSettings value = settings();
    if (!value.isValid()) {
        m_error->setText(tr("Invalid settings. Check time bounds, TIME STEP, and SAVEPER."));
        m_error->show();
        return false;
    }
    if (!m_controller || !m_controller->setSimulationSettings(value))
        return false;
    m_error->hide();
    return true;
}

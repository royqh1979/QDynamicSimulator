#include "ScalarLiteralSlider.h"

#include "DocumentController.h"

#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QSignalBlocker>
#include <QSlider>

#include <algorithm>
#include <cmath>

using namespace qds::core;

ScalarLiteralSlider::ScalarLiteralSlider(DocumentController *controller, QWidget *parent)
    : QWidget(parent)
    , m_controller(controller)
    , m_variable(new QComboBox(this))
    , m_slider(new QSlider(Qt::Horizontal, this))
    , m_value(new QDoubleSpinBox(this))
    , m_minimum(new QDoubleSpinBox(this))
    , m_maximum(new QDoubleSpinBox(this))
    , m_step(new QDoubleSpinBox(this))
{
    setObjectName(QStringLiteral("scalarLiteralControl"));
    m_variable->setObjectName(QStringLiteral("scalarLiteralVariable"));
    m_slider->setObjectName(QStringLiteral("scalarLiteralSlider"));
    m_value->setObjectName(QStringLiteral("scalarLiteralValue"));
    m_minimum->setObjectName(QStringLiteral("scalarLiteralMinimum"));
    m_maximum->setObjectName(QStringLiteral("scalarLiteralMaximum"));
    m_step->setObjectName(QStringLiteral("scalarLiteralStep"));
    m_slider->setRange(0, 10000);
    for (QDoubleSpinBox *spin : {m_value, m_minimum, m_maximum, m_step}) {
        spin->setDecimals(12);
        spin->setRange(-1.0e12, 1.0e12);
    }
    m_step->setRange(1.0e-9, 1.0e12);

    QFormLayout *form = new QFormLayout(this);
    form->addRow(tr("Variable"), m_variable);
    form->addRow(tr("Value"), m_value);
    form->addRow(tr("Minimum"), m_minimum);
    form->addRow(tr("Maximum"), m_maximum);
    form->addRow(tr("Step"), m_step);
    form->addRow(m_slider);

    connect(m_variable, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
        [this](int) { loadVariable(); });
    connect(m_slider, &QSlider::valueChanged, this, &ScalarLiteralSlider::sliderChanged);
    connect(m_slider, &QSlider::sliderPressed, this, &ScalarLiteralSlider::beginSliderMacro);
    connect(m_slider, &QSlider::sliderReleased, this, &ScalarLiteralSlider::endSliderMacro);
    connect(m_value, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this,
        &ScalarLiteralSlider::valueChanged);
    for (QDoubleSpinBox *spin : {m_minimum, m_maximum, m_step}) {
        connect(spin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this,
            &ScalarLiteralSlider::rangeChanged);
    }
    if (m_controller) {
        connect(m_controller, &DocumentController::documentChanged, this, &ScalarLiteralSlider::refresh);
        connect(m_controller, &QObject::destroyed, this, [this]() { refresh(); });
    }
    refresh();
}

ScalarLiteralSlider::~ScalarLiteralSlider()
{
    endSliderMacro();
}

void ScalarLiteralSlider::selectVariable(EntityId id)
{
    const int index = m_variable->findData(static_cast<qulonglong>(id));
    if (index >= 0)
        m_variable->setCurrentIndex(index);
}

EntityId ScalarLiteralSlider::currentId() const
{
    return static_cast<EntityId>(m_variable->currentData().toULongLong());
}

void ScalarLiteralSlider::refresh(const ChangeNotification &notification)
{
    if (notification.documentReset) {
        m_ranges.clear();
        m_sliderMacro = false;
    }
    const EntityId selected = notification.documentReset ? 0 : currentId();
    QVector<QPair<QString, EntityId>> entries;
    if (m_controller) {
        for (const ModelElement &element : m_controller->document().model().elements()) {
            if (m_controller->document().isScalarLiteralVariable(element.id()))
                entries.push_back({element.displayName(), element.id()});
        }
    }
    std::sort(entries.begin(), entries.end(), [](const auto &left, const auto &right) {
        const int folded = QString::compare(left.first, right.first, Qt::CaseInsensitive);
        return folded != 0 ? folded < 0 : left.second < right.second;
    });
    m_updating = true;
    m_variable->clear();
    int selectedIndex = -1;
    for (int index = 0; index < entries.size(); ++index) {
        m_variable->addItem(entries[index].first, static_cast<qulonglong>(entries[index].second));
        if (entries[index].second == selected)
            selectedIndex = index;
    }
    for (auto it = m_ranges.begin(); it != m_ranges.end();) {
        if (!m_controller || !m_controller->document().isScalarLiteralVariable(it.key()))
            it = m_ranges.erase(it);
        else
            ++it;
    }
    m_variable->setCurrentIndex(selectedIndex >= 0 ? selectedIndex : (entries.isEmpty() ? -1 : 0));
    m_updating = false;
    loadVariable();
}

void ScalarLiteralSlider::loadVariable()
{
    if (m_updating)
        return;
    const EntityId id = currentId();
    const auto *element = m_controller
        ? dynamic_cast<const ModelElement *>(m_controller->document().find(id)) : nullptr;
    const std::optional<double> literal = element && m_controller->document().isScalarLiteralVariable(id)
        ? numericLiteralValue(element->formula()) : std::nullopt;
    for (QWidget *widget : {static_cast<QWidget *>(m_slider), static_cast<QWidget *>(m_value),
             static_cast<QWidget *>(m_minimum), static_cast<QWidget *>(m_maximum), static_cast<QWidget *>(m_step)})
        widget->setEnabled(literal.has_value());
    if (!literal)
        return;

    const bool initializeRange = !m_ranges.contains(id);
    RangeState &range = m_ranges[id];
    if (initializeRange) {
        const double span = std::max(1.0, std::abs(*literal));
        range = {*literal - span, *literal + span, span / 100.0};
    }
    range.minimum = std::min(range.minimum, *literal);
    range.maximum = std::max(range.maximum, *literal);
    m_updating = true;
    m_minimum->setValue(range.minimum);
    m_maximum->setValue(range.maximum);
    m_step->setValue(range.step);
    m_value->setRange(range.minimum, range.maximum);
    m_value->setSingleStep(range.step);
    m_value->setValue(*literal);
    m_updating = false;
    updateSlider(*literal);
}

void ScalarLiteralSlider::rangeChanged()
{
    if (m_updating)
        return;
    const EntityId id = currentId();
    const auto *element = m_controller
        ? dynamic_cast<const ModelElement *>(m_controller->document().find(id)) : nullptr;
    const std::optional<double> literal = element ? numericLiteralValue(element->formula()) : std::nullopt;
    if (!literal)
        return;
    RangeState &range = m_ranges[id];
    range.minimum = std::min(m_minimum->value(), *literal);
    range.maximum = std::max(m_maximum->value(), *literal);
    if (range.minimum > range.maximum)
        range.maximum = range.minimum;
    range.step = m_step->value();
    m_updating = true;
    m_minimum->setValue(range.minimum);
    m_maximum->setValue(range.maximum);
    m_value->setRange(range.minimum, range.maximum);
    m_value->setSingleStep(range.step);
    m_value->setValue(*literal);
    m_updating = false;
    updateSlider(*literal);
}

void ScalarLiteralSlider::sliderChanged(int position)
{
    if (m_updating || !m_controller)
        return;
    const EntityId id = currentId();
    const RangeState range = m_ranges.value(id);
    const double raw = range.minimum + (range.maximum - range.minimum) * position / 10000.0;
    const double stepped = range.minimum + std::round((raw - range.minimum) / range.step) * range.step;
    const double value = std::clamp(stepped, range.minimum, range.maximum);
    m_updating = true;
    m_value->setValue(value);
    m_updating = false;
    m_controller->setScalarLiteralValue(id, value);
}

void ScalarLiteralSlider::valueChanged(double value)
{
    if (m_updating || !m_controller)
        return;
    m_controller->setScalarLiteralValue(currentId(), value);
    updateSlider(value);
}

void ScalarLiteralSlider::updateSlider(double value)
{
    const RangeState range = m_ranges.value(currentId());
    const double fraction = range.maximum > range.minimum
        ? (value - range.minimum) / (range.maximum - range.minimum) : 0.0;
    const QSignalBlocker blocker(m_slider);
    m_slider->setValue(static_cast<int>(std::round(std::clamp(fraction, 0.0, 1.0) * 10000.0)));
}

void ScalarLiteralSlider::beginSliderMacro()
{
    if (m_sliderMacro || !m_controller || currentId() == 0)
        return;
    m_controller->undoStack().beginMacro(tr("Adjust scalar literal"));
    m_sliderMacro = true;
}

void ScalarLiteralSlider::endSliderMacro()
{
    if (!m_sliderMacro)
        return;
    if (m_controller)
        m_controller->undoStack().endMacro();
    m_sliderMacro = false;
}

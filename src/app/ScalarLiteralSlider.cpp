#include "ScalarLiteralSlider.h"

#include "DocumentController.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QSignalBlocker>
#include <QSlider>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

using namespace qds::core;

namespace {

QString displayNumber(double value)
{
    return QString::number(value, 'g', 12);
}

} // namespace

ScalarLiteralSlider::ScalarLiteralSlider(DocumentController *controller, QWidget *parent)
    : QWidget(parent)
    , m_controller(controller)
    , m_slider(new QSlider(Qt::Horizontal, this))
    , m_minimum(new QLabel(this))
    , m_maximum(new QLabel(this))
    , m_value(new QLabel(this))
{
    setObjectName(QStringLiteral("scalarLiteralSliderWidget"));
    m_slider->setObjectName(QStringLiteral("scalarLiteralSlider"));
    m_minimum->setObjectName(QStringLiteral("scalarLiteralMinimum"));
    m_maximum->setObjectName(QStringLiteral("scalarLiteralMaximum"));
    m_value->setObjectName(QStringLiteral("scalarLiteralValue"));
    m_minimum->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    m_maximum->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    m_value->setAlignment(Qt::AlignCenter);
    m_slider->setRange(0, 10000);
    m_slider->setStyleSheet(QStringLiteral(
        "QSlider::groove:horizontal { height: 4px; } QSlider::handle:horizontal { width: 24px; }"));

    auto *values = new QHBoxLayout;
    values->addWidget(m_minimum);
    values->addWidget(m_value, 1);
    values->addWidget(m_maximum);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(2, 2, 2, 2);
    layout->addWidget(m_slider);
    layout->addLayout(values);
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);

    connect(m_slider, &QSlider::valueChanged, this, &ScalarLiteralSlider::sliderChanged);
    connect(m_slider, &QSlider::sliderPressed, this, &ScalarLiteralSlider::beginSliderMacro);
    connect(m_slider, &QSlider::sliderReleased, this, &ScalarLiteralSlider::endSliderMacro);
    if (m_controller) {
        connect(m_controller, &DocumentController::documentChanged, this, &ScalarLiteralSlider::refresh);
        connect(m_controller, &QObject::destroyed, this, [this]() { refresh(); });
    }
    hide();
}

ScalarLiteralSlider::~ScalarLiteralSlider()
{
    endSliderMacro();
}

void ScalarLiteralSlider::selectVariable(EntityId id)
{
    m_id = id;
    loadVariable();
}

void ScalarLiteralSlider::refresh(const ChangeNotification &notification)
{
    if (notification.documentReset) {
        m_id = 0;
        loadVariable();
        return;
    }
    if (notification.updated.contains(m_id) || notification.removed.contains(m_id))
        loadVariable();
}

void ScalarLiteralSlider::loadVariable()
{
    const auto *element = m_controller
        ? dynamic_cast<const ModelElement *>(m_controller->document().find(m_id)) : nullptr;
    const std::optional<double> literal = element && m_controller->document().isScalarLiteralVariable(m_id)
        ? numericLiteralValue(element->formula()) : std::nullopt;
    if (!literal || !element->simulationRange()) {
        hide();
        return;
    }
    m_range = *element->simulationRange();
    m_minimum->setText(displayNumber(m_range.minimum));
    m_maximum->setText(displayNumber(m_range.maximum));
    m_value->setText(displayNumber(*literal));
    updateSlider(*literal);
    show();
}

void ScalarLiteralSlider::sliderChanged(int position)
{
    if (m_updating || !m_controller)
        return;
    const double raw = m_range.minimum + (m_range.maximum - m_range.minimum) * position / 10000.0;
    const double stepped = m_range.minimum + std::round((raw - m_range.minimum) / m_range.step) * m_range.step;
    const double value = std::clamp(stepped, m_range.minimum, m_range.maximum);
    m_updating = true;
    m_value->setText(displayNumber(value));
    m_updating = false;
    m_controller->setScalarLiteralValue(m_id, value);
}

void ScalarLiteralSlider::updateSlider(double value)
{
    if (m_slider->isSliderDown())
        return;
    const double fraction = m_range.maximum > m_range.minimum
        ? (value - m_range.minimum) / (m_range.maximum - m_range.minimum) : 0.0;
    const QSignalBlocker blocker(m_slider);
    m_slider->setValue(static_cast<int>(std::round(std::clamp(fraction, 0.0, 1.0) * 10000.0)));
}

void ScalarLiteralSlider::beginSliderMacro()
{
    if (m_sliderMacro || !m_controller || m_id == 0)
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

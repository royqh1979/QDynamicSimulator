#pragma once

#include <core/ChangeSet.h>
#include <core/Document.h>

#include <QHash>
#include <QPointer>
#include <QWidget>

class DocumentController;
class QComboBox;
class QDoubleSpinBox;
class QSlider;

class ScalarLiteralSlider : public QWidget
{
    Q_OBJECT

public:
    explicit ScalarLiteralSlider(DocumentController *controller, QWidget *parent = nullptr);
    ~ScalarLiteralSlider() override;
    void selectVariable(qds::core::EntityId id);

private:
    struct RangeState {
        double minimum = -1.0;
        double maximum = 1.0;
        double step = 0.01;
    };

    void refresh(const qds::core::ChangeNotification &notification = {});
    void loadVariable();
    void rangeChanged();
    void sliderChanged(int position);
    void valueChanged(double value);
    void updateSlider(double value);
    qds::core::EntityId currentId() const;
    void beginSliderMacro();
    void endSliderMacro();

    QPointer<DocumentController> m_controller;
    QComboBox *m_variable;
    QSlider *m_slider;
    QDoubleSpinBox *m_value;
    QDoubleSpinBox *m_minimum;
    QDoubleSpinBox *m_maximum;
    QDoubleSpinBox *m_step;
    QHash<qds::core::EntityId, RangeState> m_ranges;
    bool m_updating = false;
    bool m_sliderMacro = false;
};

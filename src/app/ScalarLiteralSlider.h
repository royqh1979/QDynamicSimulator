#pragma once

#include <core/ChangeSet.h>
#include <core/Document.h>

#include <QPointer>
#include <QWidget>

class DocumentController;
class QLabel;
class QSlider;

class ScalarLiteralSlider : public QWidget
{
    Q_OBJECT

public:
    explicit ScalarLiteralSlider(DocumentController *controller, QWidget *parent = nullptr);
    ~ScalarLiteralSlider() override;
    void selectVariable(qds::core::EntityId id);

private:
    void refresh(const qds::core::ChangeNotification &notification = {});
    void loadVariable();
    void sliderChanged(int position);
    void updateSlider(double value);
    void beginSliderMacro();
    void endSliderMacro();

    QPointer<DocumentController> m_controller;
    QSlider *m_slider;
    QLabel *m_minimum;
    QLabel *m_maximum;
    QLabel *m_value;
    qds::core::EntityId m_id = 0;
    qds::core::SimulationRange m_range;
    bool m_updating = false;
    bool m_sliderMacro = false;
};

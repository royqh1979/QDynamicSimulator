#pragma once

#include <QDoubleSpinBox>

class NumericSpinBox : public QDoubleSpinBox
{
    Q_OBJECT

public:
    using QDoubleSpinBox::QDoubleSpinBox;

protected:
    QString textFromValue(double value) const override
    {
        return QString::number(value, 'g', 12);
    }
};

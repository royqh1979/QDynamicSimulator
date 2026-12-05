#pragma once

#include "AppSettings.h"
#include "SettingsDialog.h"

class QComboBox;
class QFontComboBox;
class NumericSpinBox;
class QSpinBox;

class AppearanceSettingsPage : public SettingsPage
{
    Q_OBJECT

public:
    explicit AppearanceSettingsPage(QWidget *parent = nullptr);

    void load() override;
    void apply() override;

signals:
    void applied(const AppearanceSettings &settings);

private:
    QFontComboBox *m_fontFamily;
    QSpinBox *m_fontSize;
    NumericSpinBox *m_iconScale;
    QComboBox *m_language;
};

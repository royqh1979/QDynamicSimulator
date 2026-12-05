#pragma once

#include <QSize>
#include <QString>

struct AppearanceSettings {
    QString fontFamily;
    int fontPixelSize = 12;
    double iconSizeScale = 2.0;
    QString language;

    QSize iconSize() const;
};

AppearanceSettings defaultAppearanceSettings();
AppearanceSettings loadAppearanceSettings();
void saveAppearanceSettings(const AppearanceSettings &settings);

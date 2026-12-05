#include "Translation.h"

#include "AppSettings.h"

#include <QCoreApplication>
#include <QLocale>
#include <QTranslator>

void installApplicationTranslation(QCoreApplication &application)
{
    const AppearanceSettings settings = loadAppearanceSettings();
    const bool chinese = settings.language == QStringLiteral("zh_CN")
        || (settings.language == QStringLiteral("system") && QLocale::system().language() == QLocale::Chinese);
    if (!chinese)
        return;
    auto *translator = new QTranslator(&application);
    if (translator->load(QStringLiteral(":/i18n/qds_zh_CN.qm")))
        application.installTranslator(translator);
    else
        delete translator;
}

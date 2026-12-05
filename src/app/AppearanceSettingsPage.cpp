#include "AppearanceSettingsPage.h"

#include "NumericSpinBox.h"

#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFontComboBox>
#include <QFormLayout>
#include <QLabel>
#include <QSpinBox>
#include <QVBoxLayout>

AppearanceSettingsPage::AppearanceSettingsPage(QWidget *parent)
    : SettingsPage(tr("Appearance"), QIcon(QStringLiteral(":/icons/palette.svg")), parent)
    , m_fontFamily(new QFontComboBox(this))
    , m_fontSize(new QSpinBox(this))
    , m_iconScale(new NumericSpinBox(this))
    , m_language(new QComboBox(this))
{
    setObjectName(QStringLiteral("appearanceSettingsPage"));
    m_fontFamily->setObjectName(QStringLiteral("appearanceFontFamily"));
    m_fontSize->setObjectName(QStringLiteral("appearanceFontSize"));
    m_iconScale->setObjectName(QStringLiteral("appearanceIconScale"));
    m_language->setObjectName(QStringLiteral("appearanceLanguage"));
    m_fontSize->setRange(6, 96);
    m_iconScale->setRange(1.0, 4.0);
    m_iconScale->setDecimals(2);
    m_iconScale->setSingleStep(0.1);
    m_language->addItem(tr("System default"), QStringLiteral("system"));
    m_language->addItem(tr("English"), QStringLiteral("en"));
    m_language->addItem(tr("Chinese"), QStringLiteral("zh_CN"));

    auto *form = new QFormLayout;
    form->addRow(tr("Interface font"), m_fontFamily);
    form->addRow(tr("Font size (px)"), m_fontSize);
    form->addRow(tr("Icon Zoom Ratio"), m_iconScale);
    form->addRow(tr("Language"), m_language);
    auto *languageNote = new QLabel(tr("Language changes take effect after restarting the application."), this);
    languageNote->setObjectName(QStringLiteral("appearanceLanguageNote"));
    languageNote->setWordWrap(true);
    auto *layout = new QVBoxLayout(this);
    layout->addLayout(form);
    layout->addWidget(languageNote);
    layout->addStretch(1);

    connect(m_fontFamily, &QFontComboBox::currentFontChanged, this, &SettingsPage::changed);
    connect(m_fontSize, QOverload<int>::of(&QSpinBox::valueChanged), this, &SettingsPage::changed);
    connect(m_iconScale, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, &SettingsPage::changed);
    connect(m_language, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &SettingsPage::changed);
}

void AppearanceSettingsPage::load()
{
    const AppearanceSettings settings = loadAppearanceSettings();
    QFont font(settings.fontFamily);
    font.setPixelSize(settings.fontPixelSize);
    m_fontFamily->setCurrentFont(font);
    m_fontSize->setValue(settings.fontPixelSize);
    m_iconScale->setValue(settings.iconSizeScale);
    const int languageIndex = m_language->findData(settings.language);
    m_language->setCurrentIndex(languageIndex >= 0 ? languageIndex : 0);
}

bool AppearanceSettingsPage::apply()
{
    AppearanceSettings settings;
    settings.fontFamily = m_fontFamily->currentFont().family();
    settings.fontPixelSize = m_fontSize->value();
    settings.iconSizeScale = m_iconScale->value();
    settings.language = m_language->currentData().toString();
    saveAppearanceSettings(settings);
    emit applied(settings);
    return true;
}

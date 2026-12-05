#include "SettingsDialog.h"

#include <QDialogButtonBox>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QSplitter>
#include <QStackedWidget>
#include <QVBoxLayout>

SettingsPage::SettingsPage(const QString &title, const QIcon &icon, QWidget *parent)
    : QWidget(parent)
    , m_title(title)
    , m_icon(icon)
{
}

SettingsDialog::SettingsDialog(QWidget *parent)
    : QDialog(parent)
    , m_pageList(new QListWidget(this))
    , m_pageTitle(new QLabel(this))
    , m_pages(new QStackedWidget(this))
    , m_buttons(new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Apply | QDialogButtonBox::Cancel, this))
{
    setObjectName(QStringLiteral("settingsDialog"));
    setWindowTitle(tr("Settings"));
    m_pageList->setObjectName(QStringLiteral("settingsPageList"));
    m_pageTitle->setObjectName(QStringLiteral("settingsPageTitle"));
    m_pages->setObjectName(QStringLiteral("settingsPages"));
    m_buttons->setObjectName(QStringLiteral("settingsButtons"));
    m_pageList->setIconSize(QSize(24, 24));
    m_pageList->setMaximumWidth(220);
    m_pageTitle->setStyleSheet(QStringLiteral("font-weight: bold;"));

    auto *pageLayout = new QVBoxLayout;
    pageLayout->addWidget(m_pageTitle);
    pageLayout->addWidget(m_pages, 1);
    auto *splitter = new QSplitter(this);
    splitter->addWidget(m_pageList);
    auto *pageContainer = new QWidget(splitter);
    pageContainer->setLayout(pageLayout);
    splitter->addWidget(pageContainer);
    splitter->setStretchFactor(0, 0);
    splitter->setStretchFactor(1, 1);
    splitter->setSizes({180, 540});
    auto *layout = new QVBoxLayout(this);
    layout->addWidget(splitter, 1);
    layout->addWidget(m_buttons);
    resize(760, 520);

    connect(m_pageList, &QListWidget::currentRowChanged, this, [this](int row) {
        m_pages->setCurrentIndex(row);
        m_pageTitle->setText(row >= 0 ? m_pageList->item(row)->text() : QString());
    });
    connect(m_buttons->button(QDialogButtonBox::Apply), &QPushButton::clicked,
        this, &SettingsDialog::applyPages);
    connect(m_buttons, &QDialogButtonBox::accepted, this, &SettingsDialog::accept);
    connect(m_buttons, &QDialogButtonBox::rejected, this, &SettingsDialog::reject);
    m_buttons->button(QDialogButtonBox::Apply)->setObjectName(QStringLiteral("settingsApplyButton"));
    m_buttons->button(QDialogButtonBox::Ok)->setObjectName(QStringLiteral("settingsOkButton"));
    updateApplyEnabled();
}

void SettingsDialog::addPage(SettingsPage *page)
{
    if (!page)
        return;
    const int index = m_pages->addWidget(page);
    auto *item = new QListWidgetItem(page->icon(), page->title(), m_pageList);
    item->setData(Qt::UserRole, index);
    page->load();
    connect(page, &SettingsPage::changed, this, [this]() {
        m_dirty = true;
        updateApplyEnabled();
    });
    if (index == 0)
        m_pageList->setCurrentRow(0);
    updateApplyEnabled();
}

int SettingsDialog::pageCount() const
{
    return m_pages->count();
}

void SettingsDialog::applyPages()
{
    for (int index = 0; index < m_pages->count(); ++index) {
        if (auto *page = qobject_cast<SettingsPage *>(m_pages->widget(index)))
            page->apply();
    }
    m_dirty = false;
    updateApplyEnabled();
}

void SettingsDialog::updateApplyEnabled()
{
    const bool hasPages = m_pages->count() > 0;
    m_buttons->button(QDialogButtonBox::Apply)->setEnabled(m_dirty && hasPages);
    m_buttons->button(QDialogButtonBox::Ok)->setEnabled(hasPages);
}

void SettingsDialog::accept()
{
    applyPages();
    QDialog::accept();
}

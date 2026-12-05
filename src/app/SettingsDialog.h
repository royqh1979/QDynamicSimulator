#pragma once

#include <QDialog>
#include <QIcon>

class QDialogButtonBox;
class QLabel;
class QListWidget;
class QStackedWidget;

class SettingsPage : public QWidget
{
    Q_OBJECT

public:
    SettingsPage(const QString &title, const QIcon &icon, QWidget *parent = nullptr);

    const QString &title() const { return m_title; }
    const QIcon &icon() const { return m_icon; }
    virtual void load() = 0;
    virtual bool apply() = 0;

signals:
    void changed();

private:
    QString m_title;
    QIcon m_icon;
};

class SettingsDialog : public QDialog
{
    Q_OBJECT

public:
    explicit SettingsDialog(QWidget *parent = nullptr);

    void addPage(SettingsPage *page);
    int pageCount() const;
    bool applyPages();
    void accept() override;

signals:
    void aboutToApplyPages();
    void pagesApplied(bool success);

private:
    void updateApplyEnabled();
    void changePage(int row);
    void discardChanges();
    void restorePageListRow();

    QListWidget *m_pageList;
    QLabel *m_pageTitle;
    QStackedWidget *m_pages;
    QDialogButtonBox *m_buttons;
    bool m_dirty = false;
    int m_currentRow = -1;
    bool m_changingPage = false;
};

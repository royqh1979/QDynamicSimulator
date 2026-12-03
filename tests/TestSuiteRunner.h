#pragma once

#include <QObject>
#include <QString>
#include <QTest>
#include <QVector>

#include <memory>

namespace qds::testing {

class TestSuiteRunner
{
public:
    using Factory = QObject *(*)();

    TestSuiteRunner(int argc, char **argv)
    {
        m_arguments.push_back(argv[0]);
        for (int index = 1; index < argc; ++index) {
            const QString argument = QString::fromLocal8Bit(argv[index]);
            if (argument == QStringLiteral("--suite")) {
                if (index + 1 >= argc) {
                    m_valid = false;
                    return;
                }
                m_suite = QString::fromLocal8Bit(argv[++index]);
            } else if (argument.startsWith(QStringLiteral("--suite="))) {
                m_suite = argument.mid(QStringLiteral("--suite=").size());
            } else {
                m_arguments.push_back(argv[index]);
            }
        }
    }

    void run(Factory factory)
    {
        if (!m_valid)
            return;
        std::unique_ptr<QObject> test(factory());
        QString className = QString::fromLatin1(test->metaObject()->className());
        className = className.split(QStringLiteral("::")).last();
        if (m_suite != QStringLiteral("all") && m_suite != className)
            return;
        m_matched = true;
        m_status |= QTest::qExec(test.get(), m_arguments.size(), m_arguments.data());
    }

    int finish() const
    {
        if (!m_valid) {
            qWarning("--suite requires a name");
            return 2;
        }
        if (!m_matched) {
            qWarning("Unknown test suite: %s", qPrintable(m_suite));
            return 2;
        }
        return m_status;
    }

private:
    QString m_suite = QStringLiteral("all");
    QVector<char *> m_arguments;
    bool m_valid = true;
    bool m_matched = false;
    int m_status = 0;
};

} // namespace qds::testing

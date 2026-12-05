#include <QDir>
#include <QFile>
#include <QIcon>
#include <QtTest>

class TestIcons : public QObject
{
    Q_OBJECT

private slots:

    void allSvgIconsRender()
    {
        QDir directory(QStringLiteral(":/icons"));
        const QStringList files = directory.entryList({QStringLiteral("*.svg")}, QDir::Files);
        QCOMPARE(files.size(), 54);
        for (const QString &file : files) {
            const QString path = directory.absoluteFilePath(file);
            const QIcon icon(path);
            QVERIFY2(!icon.isNull(), qPrintable(path));
            QVERIFY2(!icon.pixmap(24, 24).isNull(), qPrintable(path));
            QVERIFY2(!icon.pixmap(48, 48).isNull(), qPrintable(path));
        }
    }

    void variableAndStockUseOnlyStrokes()
    {
        for (const QString &name : {QStringLiteral("variable"), QStringLiteral("stock")}) {
            QFile file(QStringLiteral(":/icons/%1.svg").arg(name));
            QVERIFY(file.open(QIODevice::ReadOnly));
            const QByteArray svg = file.readAll();
            QVERIFY(!svg.contains("<text"));
            QVERIFY(!svg.contains("font-"));
            QVERIFY(svg.contains("stroke-width=\"1.7\""));
            QVERIFY(svg.contains("<path"));
        }
    }
};

QObject *createTestIcons()
{
    return new TestIcons;
}
#include "TestIcons.moc"

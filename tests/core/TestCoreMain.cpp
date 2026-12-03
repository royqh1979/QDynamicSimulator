#include "TestSuiteRunner.h"

#include <QCoreApplication>

QObject *createTestDocument();
QObject *createTestArrays();

int main(int argc, char **argv)
{
    QCoreApplication application(argc, argv);
    qds::testing::TestSuiteRunner runner(argc, argv);
    runner.run(createTestDocument);
    runner.run(createTestArrays);
    return runner.finish();
}

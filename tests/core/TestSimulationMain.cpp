#include "TestSuiteRunner.h"

#include <QCoreApplication>

QObject *createTestSimulationSettings();
QObject *createTestSimulation();
QObject *createTestDataCompiler();
QObject *createTestDataQueries();

int main(int argc, char **argv)
{
    QCoreApplication application(argc, argv);
    qds::testing::TestSuiteRunner runner(argc, argv);
    runner.run(createTestSimulationSettings);
    runner.run(createTestSimulation);
    runner.run(createTestDataCompiler);
    runner.run(createTestDataQueries);
    return runner.finish();
}

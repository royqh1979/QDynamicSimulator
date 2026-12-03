#include "TestSuiteRunner.h"

#include <QCoreApplication>

QObject *createTestSimultaneous();
QObject *createTestFindZero();
QObject *createTestDepreciation();
QObject *createTestIrr();
QObject *createTestQueueState();
QObject *createTestConveyor();
QObject *createTestDelayBatch();
QObject *createTestArrayShift();

int main(int argc, char **argv)
{
    QCoreApplication application(argc, argv);
    qds::testing::TestSuiteRunner runner(argc, argv);
    runner.run(createTestSimultaneous);
    runner.run(createTestFindZero);
    runner.run(createTestDepreciation);
    runner.run(createTestIrr);
    runner.run(createTestQueueState);
    runner.run(createTestConveyor);
    runner.run(createTestDelayBatch);
    runner.run(createTestArrayShift);
    return runner.finish();
}

#include "TestSuiteRunner.h"

#include <QCoreApplication>

QObject *createTestXmileFile();
QObject *createTestMdlFile();
QObject *createTestExternalData();
QObject *createTestDatFile();
QObject *createTestArrayFiles();
QObject *createTestMacroFiles();
QObject *createTestSimulationResults();
#ifdef QDS_ENABLE_XMILE_CORPUS_TESTS
QObject *createTestXmileCorpus();
#endif

int main(int argc, char **argv)
{
    QCoreApplication application(argc, argv);
    qds::testing::TestSuiteRunner runner(argc, argv);
    runner.run(createTestXmileFile);
    runner.run(createTestMdlFile);
    runner.run(createTestExternalData);
    runner.run(createTestDatFile);
    runner.run(createTestArrayFiles);
    runner.run(createTestMacroFiles);
    runner.run(createTestSimulationResults);
#ifdef QDS_ENABLE_XMILE_CORPUS_TESTS
    runner.run(createTestXmileCorpus);
#endif
    return runner.finish();
}

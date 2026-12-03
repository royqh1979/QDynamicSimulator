#include "TestSuiteRunner.h"

#include <QCoreApplication>

QObject *createTestFormula();
QObject *createTestAnalysis();
QObject *createTestEvaluation();
QObject *createTestArrayEvaluation();
QObject *createTestMacros();
QObject *createTestMacroExpansion();
QObject *createTestDependencyAnalysis();

int main(int argc, char **argv)
{
    QCoreApplication application(argc, argv);
    qds::testing::TestSuiteRunner runner(argc, argv);
    runner.run(createTestFormula);
    runner.run(createTestAnalysis);
    runner.run(createTestEvaluation);
    runner.run(createTestArrayEvaluation);
    runner.run(createTestMacros);
    runner.run(createTestMacroExpansion);
    runner.run(createTestDependencyAnalysis);
    return runner.finish();
}

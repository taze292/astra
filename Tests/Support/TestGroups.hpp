#pragma once

namespace Astra::Tests
{
void TestLanguage();
void TestClasses();
void TestControlFlow();
void TestEndlessLoops();
void TestOutput();
void TestNames();
void TestLocators();
void TestTables();
void TestOptions();
void TestInlineFunctions();
void TestOptimizations();
void TestBytecodeChecks();
void TestDamagedBytecode();
void TestCanonicalForm();
void TestBridgeScript();
void TestRegressions();
void TestScrambledCode();
void TestRandomGraphs();
void TestRearrangedCode();
void TestSimplifiedCode();
void TestVariables();

void SetCaseFilter(const char *Text);

int FinishTests();
}

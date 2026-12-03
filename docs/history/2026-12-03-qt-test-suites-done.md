# Qt Test 领域 Suite 合并重构计划

创建时间：2026-12-03 23:05:19 +0800

## 背景与问题

当前 31 个测试类分别生成独立可执行文件，CMake 重复登记编译、链接、CTest 和 all-test-targets 依赖，构建目标数量与维护成本过高。用户要求参考 RedPanda-Cpp 的 TestCase/Suite 方式合并入口，同时指出仅按 Core/IO/App 合并为三个入口仍然过大，应按仿真、公式、状态函数等领域组织；未来敏感性分析也必须独立。

## 目标模型

设置六个现有测试入口：

- `test-core`：TestDocument、TestArrays。
- `test-formula`：TestFormula、TestAnalysis、TestEvaluation、TestArrayEvaluation、TestMacros、TestMacroExpansion、TestDependencyAnalysis。
- `test-simulation`：TestSimulationSettings、TestSimulation、TestDataCompiler、TestDataQueries。
- `test-state-functions`：TestSimultaneous、TestFindZero、TestDepreciation、TestIrr、TestQueueState、TestConveyor、TestDelayBatch、TestArrayShift。
- `test-io`：TestXmileFile、TestMdlFile、TestExternalData、TestDatFile、TestArrayFiles、TestMacroFiles、TestSimulationResults，以及开启选项后的 TestXmileCorpus。
- `test-app`：TestEditor、TestSimulationController、TestIcons。

每个测试类仍保留原 `.cpp`、Q_OBJECT、私有 slots 和断言。类定义不做大规模头文件迁移；各文件导出一个小工厂，入口使用 QObject metaObject 类名匹配 Suite。公共 Runner 负责解析 `--suite Name`/`--suite=Name`、调用 QTest::qExec、聚合并发状态并对未知 Suite 报错。

CTest 保留现有 31 个名称，分别调用对应入口和 Suite；无参数直接运行入口时执行该领域全部测试类。未来敏感性分析新增独立 `test-sensitivity`，不在本阶段创建空壳。

## 不变量与验收

- 不删除、不合并测试函数，不修改生产代码和数值语义。
- Release 后 Debug 的 all-test-targets 只构建上述六个测试入口及既有 profile 目标；CTest 仍为原 31 项并全部通过。
- 每个 CTest 项仍只运行原测试类，保持原有进程隔离；直接运行完整入口也必须通过。
- 支持例如 `test-simulation --suite=TestSimulation dataVariables` 和 `test-data-queries` 旧用法的明确替代命令；未知 Suite 返回 2，不静默成功。
- Core 使用 QCoreApplication，IO 使用 QCoreApplication，App 使用 QApplication；静态 Qt 插件和 GUI 字体规则不变。
- QDS_ENABLE_XMILE_CORPUS_TESTS 仍可选并保留独立 CTest 项。
- 原编译定义、资源文件、Zlib、内部 include 和 Qt Svg 链接全部迁移到对应领域目标。
- 现有 profile 可执行文件不合并、不改名；更新当前文档中的旧测试可执行文件命令，history 中既有实测记录不改写。

## 步骤

1. 建立公共 Suite Runner 和六个 main；各原测试 cpp 只移除 QTEST_MAIN/QTEST_APPLESS_MAIN，保留 moc include，并导出工厂。
2. 重写 tests/core、tests/io、tests/app CMake 目标，集中迁移编译定义、资源与链接依赖；保留 CTest 原名。
3. 先构建 Release 六入口，逐项执行原 31 个 CTest；再直接执行六个完整入口验证同进程 Suite 组合。
4. 执行 Debug 全量回归，检查 Suite/函数过滤、未知 Suite、XMILE corpus 配置和 profile 目标。
5. 更新 AGENTS、当前 profile/设计文档及本计划实际结果；自审无旧目标引用后停止等待审核，不自动提交或合并。

## 非目标

- 不按“一个测试函数一个类”拆分现有测试类。
- 不为未来敏感性分析、蒙特卡洛或参数扫描创建空目标。
- 不借重构修改测试数据、黄金文件、Qt 版本、生产依赖或 profile 算法。

## 实施结果

- 已建立公共 `tests/TestSuiteRunner.h` 和六个领域 main；31 个原测试 cpp 均保留原类、slots、moc include 和断言，仅以工厂替换 QTEST_MAIN/QTEST_APPLESS_MAIN。
- CMake 已合并为 `test-core`、`test-formula`、`test-simulation`、`test-state-functions`、`test-io`、`test-app`；CTest 保留原 31 个名称并逐项指定 Suite。没有创建敏感性分析空目标。
- `--suite=TestSimulation dataVariables` 通过；`--suite=NoSuchSuite` 明确返回 2。六个入口无参数直接运行均通过，包含 App 同进程连续执行 TestEditor、TestSimulationController、TestIcons。
- 首次 Release CTest 仅 allocateAvailableModel 失败，根因是迁移时误把 QDS_ALLOCATE_AVAILABLE_OUTPUT_PATH 写到 tests/data；按 master 原定义恢复为 3rdparty/test-models 后原场景通过，未修改夹具或跳过断言。
- 最终 Release、Debug 均构建 all-test-targets 且 CTest 31/31 通过。额外以 QDS_ENABLE_XMILE_CORPUS_TESTS=ON 配置独立 Release 构建，io-xmile-corpus 1/1 通过。
- all-profile-targets 构建通过，`profile-data.exe 100` 实跑及 checksum 对照通过；profile 目标和算法未改动。
- AGENTS、README 和当前 profile 中的诊断命令已更新为领域入口加 `--suite`；history 中的旧实测命令保持不变。
- `git diff --check` 通过。实现与验证完成后用户已授权提交、合并和推送；具体提交与合并标识见 git log。

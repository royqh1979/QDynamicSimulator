# 非 callback Lambda 清理计划

创建时间：2026-12-02 18:19:08 +0800

分支：`refactor/non-callback-lambdas`。

## 目标与范围

将 `src/` 生产代码中保存后本地调用、用于代替普通函数的 lambda 全部改为匿名命名空间普通函数或合适的成员函数，包括局部递归 `std::function`。保留直接传给 STL 算法、Qt 信号槽及 `EvaluationContext` 等接口的真正 callback。按用户后续明确范围，只清理 `src/` 生产代码；测试、profile 和其他脚手架小程序允许使用 lambda，本轮不处理。

不改变公式求值、依赖分析、仿真调度、模型持久化、编辑命令或界面行为。Lambda 对象大小本身不作为性能论据；本次重构以显式依赖、职责边界和可控代码布局为目的。

## 方法

1. 扫描 `auto name = [...]`、显式 `std::function` 及跨行定义，逐项确认调用方式，区分普通辅助逻辑和 callback。
2. Core 优先处理 `SimulationRunner::run()` 中的大捕获 lambda，再处理公式求值、依赖图和优化器；普通函数通过显式参数取得所需状态，不为保留 lambda 而引入平行运行时模型。
3. IO 与 App 使用匿名命名空间辅助函数或私有成员函数；Qt callback 本身保留，局部 action 创建等普通辅助逻辑移出构造函数。
4. 每阶段编译并运行相关 Qt Test。完成后再次扫描，确认剩余 lambda 都有真实 callback 用途。
5. 使用 `profile-simulation 1000` 与 `profile-array-shift 100 1000 16` 对照普通标量 Euler/RK4、数组 Euler 和 SHIFT；结合符号大小或热点检查异常，不把单次波动当成回退。
6. 先 Release 后 Debug 构建 `all-test-targets` 并运行完整 CTest，执行 `git diff --check` 和范围审核。

## 基线与验收

- 功能基线：`master` 合并提交 `d73e7c2`。
- 性能基线沿用同代码普通函数版本：标量 Euler 三轮中位数 284.825 ms，标量 RK4 770.356 ms，16 元素 Euler 2291.50 ms；SHIFT Euler 73.6372 ms、RK4 199.988 ms。
- 所有非 callback lambda 均有普通函数替代，保留 callback 的捕获和寿命不变。
- 单元测试、完整 Release/Debug 回归和 checksum 均通过；同场景 profile 未出现未经解释的显著回退。
- 完成后停止并报告，不自动提交、合并、推送或清理现有对照现场。


## 实施与性能结果

- Core 的公式求值、Lookup、分配、依赖分析、宏优化和 Simulation 非 callback lambda 已改为普通函数。`SimulationFormulaRuntime` 只保存公式执行所需的显式引用，`SimulationExecutionContext` 只负责当前状态选择，没有引入平行执行模型。
- IO 的 XML/MDL/QDS 辅助逻辑和 App 的菜单创建、控制柄、剪贴板命令辅助逻辑已改为普通函数或私有成员函数。真正用于排序、Qt 信号槽、公式接口和命令对象的 callback 保留。
- 专项验证通过：Formula 10/10、Evaluation 31/31、ArrayEvaluation 18/18、Simulation 47/47、ArrayShift 8/8、Analysis 6/6、MacroExpansion 15/15、XMILE 15/15、MDL 35/35、SimulationResults 42/42、Editor 77/77、SimulationController 11/11。
- 生产代码扫描仅剩排序比较器和 Qt 剪贴板 callback；测试/profile 脚手架按用户要求不处理。
- `profile-simulation 1000` 三轮中位数：标量 Euler 284.185 ms（基线 284.825，-0.22%），标量 RK4 752.404 ms（基线 770.356，-2.33%），16 元素 Euler 2269.74 ms（基线 2291.50，-0.95%）。
- `profile-array-shift 100 1000 16`：Euler 72.5007 ms、RK4 195.647 ms、16 组 full reference 704.620 ms、起始下标 852.218 ms；checksum、移动批次和分配规模不变，未见回退。
- 原始输出保留在 `/r/profile-array-shift-comparison/non-callback-lambda-r1.txt` 至 `r3.txt` 和 `non-callback-lambda-array-shift.txt`。结果详见 `docs/profile/non-callback-lambda.md`，不追加未经用户批准的优化。


## 最终验收

- Release `all-test-targets` 构建及 CTest 23/23 通过，Debug 同样为 23/23；最后空白清理后的两种全量目标也重新编译通过。
- `git diff --check` 通过，未修改 `tests/` 或 `tests/profile/`。翻译 TS 仅由标准构建更新对应源码行号，没有新增或修改界面文本。
- 范围、单元测试、性能 profile 和自我审核均已完成。当前等待用户审核，不自动提交、合并、推送或清理对照现场。

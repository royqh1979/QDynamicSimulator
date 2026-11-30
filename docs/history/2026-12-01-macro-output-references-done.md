# 宏输出参数引用语义修复计划

创建时间：2026-12-01 00:01:17 +0800

分支：`fix/macro-output-references`。

## 1. 讨论结论与背景

用户指出：宏展开时声明的输出参数应该引用生产者，而不是复制公式。代码审查确认该判断正确。

当前 `MacroExpansion.cpp` 在输出处理时读取 `produced` 的 `formulaSource/formulaRoot`，把同一公式再次展开并赋给 `target`，同时保留 produced 变量。于是：

```text
produced = 原输出公式       ← 计算一次
target   = 同一公式的克隆   ← 再计算一次
```

正确语义必须是：

```text
produced = 原输出公式       ← 只计算一次
target   = Reference(produced)
```

输出目标仍保留自己的 EntityId/nameKey、displayName、数组布局、元数据和历史，但输出表达式不得重复执行。输出目标依赖 produced，拓扑顺序应先计算生产者再读取目标。

这不只是性能问题：含 RANDOM 的输出公式可能让 produced 与 target 得到不同值；含 INTEG/DELAY/CachedValue 的输出公式可能生成两份独立状态。因此本次首先按语义 bug 修复，不作为宏专用性能特判。

此前 VSMOOTH 性能分析（分支 `perf/state-macro-analysis`，提交 `41a2236`）证明：无声明输出参数的 VSMOOTH 与手工展开性能一致，额外成本来自 input、time、主返回别名三个普通变量。该结论仍然有效，但与本输出克隆问题属于不同路径，不能用前者掩盖后者。

讨论形成的后续边界：

- 先修正输出引用语义，再讨论常量一次求值和通用纯引用别名优化。
- 不为了消除一次 Reference 读取而直接共用 StateSlot；物理槽别名需要另行设计变量身份、历史和 RK 阶段一致性。
- 不用隐藏历史、删除参数变量或给 `#` 名称加特判的方式解决问题。

## 2. 目标模型

- 每个声明的输出生产者仍是展开模型中的普通变量，按原输出公式求值一次。
- 调用方目标公式改为 produced 的 ReferenceNode，依赖图直接形成 `target -> produced`。
- 嵌套输出转发形成引用链，最终生产者只求值一次；不得再次复制任何中间公式。
- 输出目标的数组布局可以继续与生产者不同，由现有数组按维度读取规则处理；不得用位置猜测。
- 保留重复生产者、重复写入、非法目标和未知目标诊断，以及源 Document/AST 不变性。
- produced 与 target 的值必须一致，包括随机表达式、状态表达式、数组和各 RK 阶段。

## 3. 实施步骤

1. 将输出目标公式改为 produced 引用，不复制公式文本、AST 或状态节点。
2. 审查 `m_outputTargets`、原变量公式覆盖保护及编译依赖，确保不存在第二套输出生产关系或旧公式再次覆盖引用。
3. 保留现有纯宏、输出顺序、嵌套输出、数组输出和重复写入测试，新增：
   - 含 RANDOM 的输出表达式每阶段只求值一次，produced 与 target 序列一致；
   - 含 INTEG 的输出状态只有一个，produced 与 target 在 Euler/RK4 各采样点一致；
   - 嵌套输出引用链、多个输出、数组元素、默认参数和非法/重复目标；
   - 输出目标的 nameKey 历史查询及源 AST 不变性。
4. 使用现有 output-parameters profile，对比修复前后编译/运行、checksum 和分配，确认没有数值或诊断回退；必要时补充随机输出求值次数场景。
5. 更新 `call-resolution.md`、`formula-analysis.md`、`simulation.md`、NEWS 和本计划的实际结果。先 Release 后 Debug 构建 `all-test-targets all-profile-targets` 并执行 CTest，最后自我审核并停止等待用户决定。

## 4. 非目标

- 不实施常量一次求值、通用 StateSlot 别名、数组整体赋值 fast path 或 RK4 状态区 COW。
- 不改变无输出 VSMOOTH 的参数/主返回展开方式，不利用本次修复顺带进行性能重构。
- 不自动提交、合并或推送；这些操作需要用户明确授权。

## 5. 实现与初步验证

- 输出处理已删除 formulaSource/formulaRoot 的再次展开，目标公式改为 produced 的 ReferenceNode；formulaSource/issues 仅保留原诊断元数据。
- `TestMacroExpansion::outputsReferenceProducers` 直接验证输出目标是引用，produced 仍持有唯一 INTEG 调用。
- `TestSimulation::outputParametersAreEvaluatedOnce` 验证 RANDOM 输出 produced/target 全序列完全一致，以及 INTEG 输出在 Euler/RK4 下一致。TestMacroExpansion 6/6、TestSimulation 40/40 通过。
- output-parameters 三轮 checksum 不变。单输出 Euler 由 286.450 降至 285.175 ns/步，单输出 RK4 由 883.873 降至 861.317 ns/步；内部变量+输出 Euler 由 334.983 变为 338.110 ns/步。变化总体较小，本次按语义修复记录，不宣称显著性能收益。
- 正式设计与 NEWS 已同步为输出生产者引用；profile 结果追加到 `docs/profile/static-macro-expansion.md`。

## 6. 全量验收与停止点

- Release `all-test-targets all-profile-targets` 构建成功，CTest 18/18 通过；Debug 同样 18/18 通过。
- 自审确认输出目标不再克隆 formulaRoot，输出语义与文档一致；翻译文件仅为构建状态噪声，未纳入修复。
- 临时 output-parameters 输出保留在 `R:/macro-output-reference-profile`，未在用户审核前清理。
- 本次修复完成，未提交、合并或推送。后续常量求值、物理槽别名和 RK4 优化仍按独立设计讨论，不自动开始。

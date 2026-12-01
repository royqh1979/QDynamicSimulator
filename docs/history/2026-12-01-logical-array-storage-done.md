# 移除 Canonical 数组物理布局重构计划

创建时间：2026-12-01 11:48:47 +0800

分支：`refactor/logical-array-storage`。

状态：重构与验证已完成，等待用户审核。

## 1. 原因

Canonical 是执行优化，不是数组语义。当前它同时进入 EvaluationContext、SimulationRunner、Run 输出、随机/归约顺序、宏参数和 assignment，使调用目标布局与表达式求值耦合。人工异序微基准收益不能证明真实模型收益，现有 profile 还记录了时间和随机路径回退。用户决定彻底移除 Canonical，不保留开关或兼容路径。

## 2. 目标模型

- ArrayValue 的 values 始终按自身 dimensions 的逻辑行主序保存。
- EvaluationScope 只描述当前表达式的数组位置，不包含物理存储模式。
- 运算符在需要时按维度名称匹配；同顺序直接 flat，异序按局部映射。
- Stock/Flow 允许相同维度集合的不同声明顺序；编译期建立局部流量到 Stock 的映射，不通过 Canonical 规避。
- 状态、随机序列、归约、RANK 和 Run 历史天然使用逻辑顺序，不再执行 Canonical 转换。
- 宏展开和参数绑定不理解物理布局；assignment 只在写入目标时处理目标维度。
- 删除 `ArrayStorage::Order`、EvaluationContext 模式、Run Canonical 标志和专用转换入口，不保留第二套物理语义。

## 3. 迁移范围

1. ArrayStorage 只保留逻辑 strides/coordinates/flatIndex、相同布局和兼容维度判断、必要的异序值重排。
2. Evaluator 的 ArrayElementView、下标、转置、列表、归约、RANK 和随机函数全部使用逻辑顺序。
3. Simulation ArrayLayout 退化为逻辑映射；直接赋值仅在完全相同布局时共享 ArrayData，异序 assignment 显式重排 values。
4. FlowRatePlan 保存编译期异序映射；Euler/RK4 累加仍保持数值和不变量。
5. 保留全部合法测试场景，将 Canonical 专项测试改为统一逻辑语义测试；profile 删除 Canonical 对照，保留异序 Logical 负载。
6. 更新 array-access、formula-analysis、call-resolution、delay/random 文档和 NEWS；旧 profile 报告保留历史结论并明确对应已移除实现。

## 4. 不变量与测试

- 所有原有标量/数组、切片、转置、广播、异序二元、Stock/Flow 守恒、随机顺序和 Run 结果不变。
- 参数不提前继承 LHS 广播；Total(2) 与 SUM(2) 一致。
- Euler/RK4、Delay/INTEG/SMOOTH、INITIAL/PREVIOUS、输出参数和嵌套宏行为不变。
- 数组 COW、源值和历史不可变性不变。
- 不支持的维度组合继续明确报错，不通过位置猜测。

## 5. Profile 与验收

基线为当前 `e3ff892`，保存于 `/r/qds-logical-array-profile/`。使用相同 Release 环境比较：

- `profile-simulation 1000`：普通 Euler/RK4、数组 Euler、时间、随机和宏场景；
- `profile-array 100000 16`：同序/异序运算；
- `profile-delay 100 1000 16`：Delay 状态；
- `profile-integrated-state 100 1000 64 smooth_macro`：Euler/RK4 状态宏。

记录总耗时、归一化耗时、checksum 和分配，检查是否把 Canonical 转换转移到更多异序重排。完成 Release 后 Debug 的 all-test-targets 和 CTest，自审后停止等待用户审核，不自动提交、合并或推送。

## 6. 实际结果

- ArrayStorage::Order、EvaluationContext 模式、Run Canonical 标志、物理/逻辑转换和 physicalIndex 均已删除。ArrayValue、状态、随机、归约和历史统一逻辑行主序。
- 异序直接 assignment 重排 values；Stock/Flow 在 FlowRatePlan 保存编译期局部映射。ArrayLayout 仅保存逻辑 strides 和元素数。
- 全部合法测试场景保留，Canonical 专用测试配置和 profile 对照移除；异序、随机、INITIAL、输出、Delay、INTEG/SMOOTH 和 Euler/RK4 均通过。
- 当前 Logical 异序微基准与基线 Logical 基本持平（约 +0.75%），分配不变；Canonical 在人工场景仍明显更快，已明确记录这一放弃的收益。
- 配对 profile 中数组 Euler -3.66%、Delay 约 -3.5%、状态宏约 -2.6%～-3.8%；普通标量场景存在约 +2%～+6% 小回退，未伪造根因。全部 checksum 一致。
- Release 和 Debug 的 all-test-targets 与 CTest 均 18/18 通过。当前未提交、合并或推送。

详细配对数据见 `docs/profile/array-storage.md` 末节；旧 Canonical 数据保留为历史证据，不再描述现行设计。
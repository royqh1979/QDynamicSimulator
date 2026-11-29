# 仿真数组物理布局规范化计划

创建时间：2026-11-29 08:47:56 +0800

分支：`perf/canonical-array-layout`。本阶段允许实现和测试，不自动提交、合并或推送；复用标准 Release/Debug 构建目录。

## 问题与目标

ArrayValue 的 dimensions/shape 同时承担逻辑维度和物理行主序布局。不同变量以不同维度顺序声明时，Evaluator 在二元运算、映射函数、Delay 等路径反复建立维度位置、strides、坐标及重排结果。Stock/Flow 已在 Plan 预计算映射，但一般数组公式仍重复做布局工作。

目标是在不改变逻辑语义的前提下统一仿真内部物理内存顺序：

- dimensions/shape 始终保持模型声明顺序，位置下标、@n、数组字面量、显式元素方程和转置逻辑不变；
- 物理顺序按稳定 nameKey 排名统一，只排列已有维度，不展开额外维度；
- Plan 预计算逻辑下标与物理下标映射，相同物理布局的热循环直接访问 values；
- 初始化/公式结果直接形成规范物理布局，不在每步重排变量；
- 公开 ArrayValue 与 SimulationRun 输出仍按逻辑行主序解释，输出边界完成必要转换；
- 不给每个临时 ArrayData 增加布局 QVector 或另一套平行值缓存。

## 非目标

- 不改变 Document、QDS/XMILE 的数组声明或持久化顺序；
- 不改变广播、sub-range、归约、随机数取样顺序或积分算法；
- 不优化标量、字符串、外部 Data，不引入 Arena、全局缓存或共享可变 Plan；
- 不顺带重写热循环分类或 DelayState 布局。

## 方法与步骤

1. 在 `profile-array` 增加同值、不同声明顺序的二维数组二元运算，记录耗时、分配、checksum 和归一化结果，先取得生产代码基线。
2. 审计所有坐标/values 交叉访问，定义单一物理布局映射工具及 EvaluationContext 边界；列出必须转换的创建、下标、切片、转置、Delay、INITIAL、Stock/Flow 和 Run 采样点。
3. 先增加声明顺序与物理顺序不同情况下的语义测试，再实现 Plan 固定映射和内部规范化。外部通用 evaluateFormula 默认路径保持原行为。
4. 每阶段运行专项测试和同场景 profile；若新增分配或转换抵消收益，保留数据并缩小或撤回方案，不包装为优化。
5. 完成 Release 后 Debug 全量回归、自我审核、设计与 profile 文档，停止等待用户审核。

## 验收边界

- 不同声明顺序的数组二元/映射/条件/Delay/INITIAL 结果与基线一致；
- 位置/命名/@ 下标、通配/区间/切片、转置、数组字面量、显式元素方程保持逻辑顺序；
- Stock/Flow 守恒、Euler/RK4、随机序列、错误/取消和历史 Run 值语义不变；
- Run 输出及 QDS/XMILE 往返不受物理布局影响；
- profile 包含总耗时、归一化耗时、分配、checksum、基线对比及冗余分析；
- Release 和 Debug 全量测试通过，未提交、未合并，等待审核。

## 实施记录与结果

1. 基线 `profile-array 100000 16/4` 证实异序二元每次迭代比同布局多一次完整 ArrayData 重排分配；16×3 为 4858.813 ns/次、200000 次分配，4×3 为 1857.730 ns/次。
2. 采用 ArrayStorage::Order 区分通用 Logical 与仿真 Canonical，不为 ArrayData 添加布局元数据。dimensions/shape 保持声明顺序，ArrayStorage 统一坐标映射，ArrayLayout 预计算物理 strides 和逻辑 flat→物理 flat。
3. 相同维度集合的 Stock/Flow 改为直接物理 flat 累加，删除 FlowRatePlan.direct/mapping 和 ArrayLayout.mappingFrom 旧平行路径；ArrayLayout::physicalIndex 明确所有返回位置均为物理下标。
4. Run 内部保存 Canonical，arraySeries 查询恢复逻辑行主序；恒等布局直接复用句柄。随机、归约和 RANK 保持逻辑求值次序。新增二维运行期语义测试覆盖异序二元、位置/命名/@ 下标、通配/区间、转置、字面量、显式元素、RANK、浮点归约和一维/二维随机对照。
5. 首轮实现让通用 Logical 坐标路径从约 4859 增至约 9278 ns，恢复原 Logical 坐标计算后回到约 4827 ns；没有保留该回退。恒等 Run 查询和随机逐元素映射也一度增加分配，分别通过恒等句柄直达和按调用预计算映射消除，最终 Delay 分配恢复基线。
6. 测试夹具审查保留全部场景，修正了手算矩阵、保留名称与内置 RANK 冲突、一维数组误用标量 series、命名维度表达式及区间预期错误；生产语义未为错误预期让步。Canonical profile 输入也改为显式物理转换，并增加完整输出校验，避免 checksum 掩盖错误配对。
7. 最终三轮 Canonical 为 16×3：746.705–761.017 ns/次，4×3：645.580–702.599 ns/次；每次迭代分配由 2 降为 1。相对原始基线均值分别下降约 84.4% 和 64.2%。普通仿真与 Delay 两轮、全部数值和环境波动记录于 [仿真数组物理布局 Profile](../profile/array-storage.md)。

最终设计同步到 `array-access-and-computation.md`、`formula-analysis.md` 和 `simulation.md`。Release 的 all-test-targets/all-profile-targets 构建及 CTest 18/18 通过，Debug 的 all-test-targets 构建及 CTest 18/18 通过；`git diff --check` 通过。本阶段尚未提交、合并或推送，停止等待审核。

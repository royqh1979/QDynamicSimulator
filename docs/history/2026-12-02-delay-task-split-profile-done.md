# Delay 输出/采样拆分性能回退分析计划

创建时间：2026-12-02 12:50:49 +0800

分支：`profile/delay-task-split`。

## 目标

定位 `659505c` 相对 `fb0669b` 在标量 Delay profile 中约 15–30% 运行回退的实际原因。此前“只是多一次 C++ 调用”的解释证据不足，本计划不预设函数分派就是根因。

## 固定边界

- 数值结果、checksum、逻辑时刻、Euler/RK4 阶段、状态推进次数和错误行为不变。
- 比较基线 `fb0669b` 与当前 `659505c`，使用同一 MinGW GCC 8.1.0、Qt 5.15.18、相同负载和 Release 优化。
- 分析阶段不修改生产实现，不提交、合并或推送；结论后由用户决定是否另立优化方案。
- 保留基线/当前构建、gprof 输出、插桩结果和全部轮次，用户未决定前不清理。

## 方法

1. 使用独立 `-O3 -g -pg` 构建，不覆盖标准 Release。
2. 对 `material_n`、`information_n`、`continuous_delay3_rk4` 等稳定回退场景采集 gprof self-time、inclusive 调用关系和调用次数。
3. 对照 Delay 求值、输出、采样、Runner 批次、rates、积分和容器操作，区分生产热点与 `_mcount`/插桩开销。
4. 若 gprof 不足以归因，在指定路径增加编译选项隔离的插桩，记录 Delay 输出、采样、任务切换和参数求值次数；不在普通 Release 启用。
5. 形成实际证据、根因和可选建议，不做无热点依据的优化。

## 验收

- 至少两个稳定场景具有可重复的新旧对照。
- 能解释主要回退来自哪些具体函数/操作，而非仅列总耗时。
- 明确哪些差异是必要协议工作，哪些是可消除冗余，哪些仍不能确定。
- 文档记录负载、构建参数、原始数据、异常轮次和结论；等待用户决定后续。

## 实际分析结果

- 已完成基线/当前独立 `-O3 -g -pg` 构建和 `material_n` gprof。`evaluateFormula` 从 300616 增至 500816，新增 200200 次，等于每步输出与采样两次进入求值器；EvaluationResult 析构同步增加。gprof self-time 采样不足，未据此强行分配百分比。
- 新增编译选项隔离的 `tests/profile/DelayTimer.h`，对旧 combined、当前 sample-only、delayOutput、evaluate、scheduled 和 rates 进行 rdtsc 插桩。基线与当前均使用 `-O3 -DQDS_PROFILE_DELAY_TIMING`，不使用 `-pg`。
- `material_n`：基线 Delay 11,147,337 cycles，当前 sample-only 13,290,159、delayOutput 8,302,350，Delay 增量 10,444,872；总运行 63.5763→79.3957 ms。
- `information_n`：基线 10,881,906，当前 12,958,979 + 6,767,438，Delay 增量 8,844,511；总运行 55.5868→70.7089 ms。
- `continuous_delay3_rk4`：基线 35,930,733，当前 41,030,924 + 17,219,878，Delay 增量 22,320,069；总运行 81.9710→110.2466 ms。
- 结论：回退主要来自 output 与 sample 实际重复执行，而非单纯函数调用、rates、积分或分配。delayOutput 有实际状态输出成本，sample-only 与旧 combined 接近。详见 [Delay 输出/采样拆分性能回退分析](../profile/delay-task-split.md)。
- 未修改生产数值实现，未提交、合并或推送。当前仅增加可选插桩和文档；基线 worktree 也保留相同通用插桩。
- 后续候选是仅在 output 与 sample 相邻时融合执行，保持固定顺序、一次 input/time 求值和单一 DelayState。是否实施由用户决定；当前不做融合或其它优化，保留全部构建和输出供复审。

## 相邻任务融合实施约定（用户已批准）

- 仅在 `requiresSplitScheduling=true` 时执行合并；无 Delay 模型不增加遍历或 Plan 开销。
- 合并位置为统一拓扑完成后、Plan 发布前，不在 MacroExpander、DelayNode 或 Runner 中动态决定。
- 新增 `EvaluateAndSampleDelay` 执行任务，不是公式节点。所属公式只有一个 Delay 调用且 output/sample 相邻时融合；多调用、嵌套及反馈中不相邻任务保持拆分。
- 合并任务沿用同一 DelayNode/DelayState 的 combined 路径，input/time 只求值一次，主返回和状态推进次数不变。Runner 不临时跳任务。
- 以 gprof/rdtsc 已确认的主要回退为对照，复测 material、information、continuous RK4 和数组；记录合并任务数、Delay 调用次数、checksum 和总耗时。
- 测试非循环合并、反馈不合并、多 Delay 不合并、Euler/RK4、DELAYP、显式 initial 和 ACTIVE INITIAL。完成 Release 后 Debug 全量回归和自我审核后停止，未经批准不提交、合并或推送。

## 融合实现与最终结果

- 在统一拓扑后仅对 Delay 执行 `coalesceAdjacentDelayTasks`，无 Delay 不增加该步骤。普通单 Delay 的相邻 output/sample 合并为 `EvaluateAndSampleDelay`，反馈、多调用和嵌套保持拆分。
- 初次实现用运行期 Hash/容器记录合并信息，profile 证明其分配和调度成本不合理。最终改为 Plan 直接保存融合任务，Runner 的专门执行函数直接使用 task.delay 进入 combined 路径，没有融合辅助 Hash、映射或逐阶段批次容器。
- 最终普通场景 `delayOutput=0`，分配恢复基线。material_n 为 67.0521/64.7727 ms（未融合 79.3957、基线 63.5763）；information_n 为 58.6544/57.7664 ms（未融合 70.7089、基线 55.5868）；continuous_delay3_rk4 为 87.9812/84.8880 ms（未融合 110.2466、基线 81.9710）。
- 合并语义测试 13/13，Release 后 Debug 全量均 19/19。反馈仍保留 output/sample，ACTIVE INITIAL + SMOOTH 全序列及 RK4 解析解保持通过。
- 当前不继续扩大优化范围，未提交、合并或推送，等待用户审核。构建和全部插桩结果继续保留。

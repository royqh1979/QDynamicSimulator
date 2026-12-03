# Delay 输出/采样拆分性能回退分析

## 结论

标量回退主要来自 **Delay 求值路径实际重复执行**，不是单纯多一次 C++ 函数调用，也不是 rates、积分或输出数组分配增加。

旧实现每次 Delay 在一次 `Evaluator::delay()` 中完成 input/time 求值、输入写入和状态输出。新实现先执行 `delayOutput()`，再执行 sample-only。`delayOutput()` 是新增的实际状态读取和结果组装工作；sample-only 的成本与旧 combined 接近，因此 Delay 总成本明显增加。这支持“在保持任务顺序时融合相邻输出与采样”作为后续优化方向，但本轮不实施优化。

## 固定对照

- 基线：`fb0669b`；当前：`659505c`。
- 同一 MinGW GCC 8.1.0、Qt 5.15.18、相同模型、1000 步、相同 checksum。
- gprof 构建：`-O3 -g -pg`，链接 `-pg`。
- rdtsc 插桩构建：`-O3 -DQDS_PROFILE_DELAY_TIMING`，不使用 `-pg`，不覆盖正常 Release。
- 插桩源码：`tests/profile/DelayTimer.h`，仅在 `QDS_PROFILE_DELAY_TIMING` 下生效。

gprof 文件：`R:/gprof-delay-current/material_n.txt`、`R:/gprof-delay-baseline/material_n.txt`。插桩结果：`R:/delay-current-material.txt`、`R:/delay-baseline-material.txt`、`R:/delay-current-information.txt`、`R:/delay-baseline-information.txt`、`R:/delay-current-rk4.txt`、`R:/delay-baseline-rk4.txt`。

## gprof 调用次数

`material_n` 每次 Run 1000 步、共 100 次 Run：

| 操作 | fb0669b | 659505c | 差异 |
| --- | ---: | ---: | ---: |
| `evaluateFormula` | 300616 | 500816 | +200200 |
| `EvaluationResult` 析构 | 601400 | 1001900 | +400500 |
| `EvaluationScope::operator=` | 200400 | 200400 | 0 |

每步新增两次 `evaluateFormula`，与 Delay 的输出和采样分别进入求值器一致。gprof 的 self-time 采样很稀，不能仅据此分配耗时比例，因此继续使用不重叠的 rdtsc 插桩。

## rdtsc 插桩

`delay_combined` 在当前只计 sample-only，不计 `delayOutput`；基线则包含完整旧 Delay。`scheduled` 和 `evaluate` 都包含子调用，不能与 Delay 时间相加。以下只比较同一轮基线与当前，不与非插桩 Release 混比。

| 场景 | 基线 Delay cycles | 当前 sample-only | 当前 delayOutput | Delay 增量 | 总运行时间增量 |
| --- | ---: | ---: | ---: | ---: | ---: |
| material_n | 11,147,337 | 13,290,159 | 8,302,350 | +10,444,872 | 63.5763→79.3957 ms |
| information_n | 10,881,906 | 12,958,979 | 6,767,438 | +8,844,511 | 55.5868→70.7089 ms |
| continuous_delay3_rk4 | 35,930,733 | 41,030,924 | 17,219,878 | +22,320,069 | 81.9710→110.2466 ms |

`material_n` 的 sample-only 为 132.636 cycles/call，`delayOutput` 为 82.941；基线 combined 为 111.251。`delayOutput` 是有实际成本的额外工作，sample-only 并没有变成“只改一个指针”。

`rates` 调用次数保持 100100/场景，`advance` 和积分次数没有变化。总时间差异还包括 Runner、调度和代码布局变化，不能把所有剩余时间都归给同一个细节；但 Delay 路径增量足以解释主要回退。

## 根因边界

1. 非反馈模型也统一拆分，旧的一次 Delay 求值变成 output 与 sample 两次独立工作。
2. `delayOutput()` 不是历史记录，也不是空调用；它读取状态、检查参数并组装输出。
3. sample-only 仍需求值 input/time、检查形状、写输入/时间和维护状态，因此不会消除旧路径的大部分成本。
4. 新增两次求值导致 EvaluationResult、作用域设置和任务切换同步增加；编译器内联和代码布局也可能变化，但本轮没有把它们单独量化为确定比例。
5. 数组重复输出分配已经修正，插桩确认分配次数与基线一致；分配不是当前标量回退主因。

## 可选后续方案

优先评估：**当同一 Delay 的 output 与 sample 在固定任务顺序中相邻时，融合为一次 combined 执行**。必须满足：

- 中间没有依赖该 Delay 输出或影响其输入的其它任务；
- input/time 只求值一次，状态输出仍先于后续依赖任务；
- 反馈与非反馈模型都按相同相邻规则处理，不按“是否有环”选择不同语义；
- Euler/RK4、数组、DELAYP、显式 initial、随机参数和 ACTIVE INITIAL 全部回归；
- 同场景 profile 证明收益，不保留两套可独立偏离的 Delay 状态机。

也可继续削减 output/sample 的重复上下文和形状检查，但这只能减少部分固定成本，不能消除双任务本身的必要工作。当前不实施任何方案，等待用户评审。

基线和当前构建、插桩输出均暂时保留，供后续决定后继续使用。

## 相邻任务融合结果

统一拓扑后增加 `coalesceAdjacentDelayTasks`：只在存在 Delay 时运行，所属公式只有一个 Delay 且 output/sample 相邻时生成 `EvaluateAndSampleDelay`。反馈、多个和嵌套 Delay 保持拆分。融合任务由专门执行路径直接完成 combined 求值，不创建运行期融合 Hash、映射或辅助容器。

初次融合曾用每阶段 QVector/QHash 保存合并信息，导致额外分配，已确认实现不合理并完全移除。最终 Runner 按任务直接执行，普通场景 `delayOutput=0`，反馈场景仍保留独立 output/sample。

| 场景 | fb0669b | 拆分未融合 | 最终融合两轮 |
| --- | ---: | ---: | ---: |
| material_n | 63.5763 ms | 79.3957 ms | 67.0521 / 64.7727 ms |
| information_n | 55.5868 ms | 70.7089 ms | 58.6544 / 57.7664 ms |
| continuous_delay3_rk4 | 81.9710 ms | 110.2466 ms | 87.9812 / 84.8880 ms |

最终分配次数与基线一致。数组场景：Material 基线 461.1241 ms、融合 468.6770 ms；Information 基线 384.9158 ms、融合 386.1154 ms。普通 Delay 主要回退已明显缩小，反馈协议未通过合并改变顺序。

`test-formula --suite=TestDependencyAnalysis` 增加普通单 Delay 合并、反馈不合并、多/嵌套不合并、无 Delay 跳过和初始化专用 Delay 检查，13/13 通过。Release 后 Debug 全量均为 19/19。当前不再进行第二轮性能优化，等待用户审核。

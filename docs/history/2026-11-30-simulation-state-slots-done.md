# 仿真固定状态 Slot 重构计划

创建时间：2026-11-30 07:28:31 +0800

分支：`refactor/simulation-state-slots`，基于 `master` 的 `3885be7`。本任务先于多公式宏实施；多公式宏计划保留在 `2026-11-30-multi-equation-macros.md`，本任务不修改其生产代码。

## 1. 现状与目标

当前编译器已经把全局变量名称绑定为 EntityId，但 Runner 的每次全局读写仍通过 `QHash<EntityId,Value>`：

- 公式引用经 `readEntity` 调用 `constFind(id)`；
- 普通结果通过 `target[id]` 写入；
- 宏输出经 `writeEntitySlot` 调用 `find(id)`；
- 当前 DT、下一 DT 和 RK4 阶段分别复制并切换 QHash。

编译后全部模型变量及数量已经固定，哈希查询是重复工作。目标是编译期分配稠密 StateSlot，运行期以“当前阶段基址 + slot”直接访问。EntityId 继续承担 Document、诊断、Run 元数据和外部身份，不再承担热路径状态寻址。

宏局部变量已经使用 `ExecutionStack` 的 `frame base + slot` 直接访问，本任务保持该设计；后续多公式宏的主返回、输出和内部变量也复用同一方式，不引入另一套局部变量表。

## 2. 目标结构与不变量

```text
SimulationPlan（不可变）
├─ outputOrder：EntityId，外部语义与结果顺序
├─ EntityId → StateSlot：仅编译/边界映射
├─ 每个绑定变量引用：StateSlot
├─ 每个绑定输出目标：StateSlot 或 caller 局部 slot
└─ 每个 Stock/Flow/IntegratedState owner：StateSlot + 既有语义 ID

一次 Run 的每个阶段
└─ 连续 Value 状态表，所有阶段使用完全相同的 slot 布局
```

- 每个可输出模型变量恰好分配一个 StateSlot；Stock、Flow、Variable 和仅由宏输出产生的变量均包含在内。
- StateSlot 只在配套 Plan 和执行阶段内有意义，不进入 Document、历史 Run 或持久化，不取代 EntityId。
- SimulationRun 的历史序列也按同一 StateSlot 保存在连续 `VariableHistory` 容器中；执行值与历史值是两个容器，但下标完全一致。执行和采样内部路径均不再按 EntityId 查哈希表，StateSlot 仍不进入持久化或跨 Run 身份。
- 当前 DT、下一 DT 和每个 RK4 阶段使用相同 slot 数量与布局；切换阶段只切换状态表，不改变绑定节点。
- 运行期全局读写不再计算哈希或按 EntityId 查表。不得在 AST 中保存绝对 Value 地址，避免阶段切换和容器重新分配导致失效。
- 数组变量仍占一个 Value slot，元素数据由 ArrayValue/ArrayData 管理；本任务不改变 Canonical 数组布局。
- 宏输入/局部值继续使用 ExecutionStack 的固定 Value 存储，不进入模型状态表。

## 3. 迁移边界

1. Plan 在编译公式前建立稳定的 EntityId→StateSlot 映射，BoundReferenceNode 和模型输出目标保存 StateSlot。
2. EvaluationContext 的实体读写回调改为 StateSlot 语义；通用原始公式仍使用 nameKey reader，不受影响。
3. Runner 用同一布局的连续 Value 表替换当前/下一/RK4 QHash，公式执行、Stock 净流量、显式积分、输出采样和宏输出全部迁移。
4. SimulationRun 用同一 slot 的连续 VariableHistory 替换标量/数组历史 QHash；采样直接写入 `histories[slot]`，Run 变量元数据也按 slot 对齐。对外 nameKey 查询只在结果访问边界定位 slot，不进入执行热路径。
5. Plan 中公式、数组布局和 Stock/Flow 等执行访问按 StateSlot 定位；编译期诊断和对外身份仍使用 EntityId/nameKey。
6. 删除运行期及历史结果的 QHash 值通道和仅为它们服务的 reserve，不保留并行的旧执行路径。

## 4. 不得改变的语义

- 所有数值结果、checksum、样本时点、Euler/RK4 阶段时间及保存间隔。
- 初始化与运行期拓扑、Stock/Flow 守恒、显式 INTEG/FORCST/TREND、Delay/CachedValue 和随机流。
- 数组维度、物理顺序、下标、广播和 Run 的逻辑输出顺序。
- 宏实参单次求值、输出生产依赖、输出写回及 caller/callee 生命周期。
- 取消、失败前缀、诊断 EntityId/SourceSpan、Plan 移动和历史 Run 不可变性。
- QDS/MDL/XMILE 持久化与 UI 行为不变。

## 5. 基线与热点方法

使用现有 Release `profile-simulation 1000`，固定指数 Euler/RK4、16 元素数组、Lookup、时间函数、宏及分解场景；保留每轮总耗时、归一化耗时和 checksum。补充 `profile-output-parameters 1000 1000`，覆盖输出写入。

先确认基线可运行并记录三轮。必要时在独立 `-O3 -g -pg` 构建中用 gprof/调用次数确认 QHash 查询和复制占比；区分 self-time 与 inclusive 时间，不把插桩开销当成生产耗时。只有实际数据支持时才保留最终结构，不预设收益比例。

## 6. 验证与完成边界

- 新增 StateSlot 分配/绑定单元测试，覆盖 Plan 移动、缺失值、阶段隔离和输出目标。
- 现有核心、I/O、编辑器测试全部保持；特别检查 Euler/RK4、数组、宏输出、DELAYP、取消和失败。
- 对比相同负载的优化前后总耗时、每步/每元素步耗时、分配和 checksum；审查是否只把哈希成本替换成新的复制或间接访问。
- Release 后 Debug 构建 `all-test-targets all-profile-targets` 并运行全部 CTest。
- 更新 `docs/design/simulation.md`、`call-resolution.md` 和正式 profile；本文件补充实际过程及结果后标记 `-done`。
- 完成后停止等待审核，不自动提交、合并、推送，也不自动开始多公式宏生产实现。

## 7. 基线记录

首次测量时旧 `R:` 构建目录已被清空，两次失败均没有产生性能数据。按本机 Qt 5.15.18 静态 Release/GCC 8.1.0 环境重新配置后，完成以下三轮；所有 checksum 与既有预期一致。

`profile-simulation 1000`，单位为总 ms：

| 场景 | 轮次 1 | 轮次 2 | 轮次 3 |
| --- | ---: | ---: | ---: |
| Euler | 424.724 | 427.818 | 444.532 |
| RK4 | 1674.29 | 1674.18 | 1681.25 |
| 16 元素数组 Euler | 6347.56 | 6327.92 | 6408.55 |
| Lookup | 158.666 | 163.286 | 159.032 |
| 时间输入函数 | 487.316 | 479.882 | 488.081 |
| 宏 | 217.570 | 221.280 | 217.788 |

`profile-output-parameters 1000 1000`，Euler 单位为 ns/步：

| 场景 | 轮次 1 | 轮次 2 | 轮次 3 |
| --- | ---: | ---: | ---: |
| 无输出宏 | 283.635 | 282.930 | 283.865 |
| 带输出宏 | 325.769 | 323.129 | 331.343 |
| DELAYP | 510.743 | 521.209 | 512.513 |

无输出宏三轮分配均为 11000 次，带输出宏均为 14000 次；对应 checksum 为 22 和 33。后续比较必须沿用这些负载，不能用其它历史机器状态的数据替代。

独立 `-O3 -g -pg` 构建运行 `profile-simulation 1000`，gprof 记录 `QHash<EntityId,Value>::operator[]` 151,242,008 次调用、self-time 0.60 s（4.21%），另有 `value()` 21,003,000 次、析构 64,024,001 次及插入/节点复制。这证明状态哈希操作具有实际调用量和可测 self-time，并非仅凭结构推测。gprof 的 `-pg` 总耗时不与普通 Release 基线混比；100 步试运行返回既有时序 checksum 状态 26，未纳入任何基线，1000 步正式采样通过全部校验。

## 8. 设计评审补充

状态表不能只把 QHash 换成默认全零的 QVector，否则通用求值中“尚未计算”和“值为零”可能混淆。进一步评审确认：私有不可变 Plan 的初始化/拓扑顺序、失败即停止和完整阶段复制已经保证先写后读，因此 Release 不需要重复保存 initialized。Debug 保留同布局 initialized 并以 Q_ASSERT 报告内部不变量违例，不把它当作普通模型求值错误返回。StateSlot 只是 `std::size_t` 下标别名，不是聚合结构。Plan 保留 `QHash<EntityId,StateSlot>` 用于编译绑定和外部身份边界，执行/采样热路径不查询它。执行 values、历史 histories 和元数据 variables 是并列容器，同一下标始终对应同一变量。NetRateResult、Stock/Flow、显式积分和输出采样也必须使用同一布局，不能只迁移公式读写。

宏局部变量继续使用 ExecutionStack 的 `frame base + slot`，其拓扑顺序保证不会读取未计算公式，不引入模型状态表的 initialized 容器。

## 9. 首轮实现结果与待分析回退

首轮实现已移除 BoundReference、Runner、NetRateResult 和历史采样的状态哈希通道，核心 Release 测试 36+31 项通过，checksum 不变。三轮 `profile-simulation 1000` 总 ms：

| 场景 | 基线三轮 | 首轮三轮 |
| --- | --- | --- |
| Euler | 424.724 / 427.818 / 444.532 | 254.603 / 258.447 / 256.678 |
| RK4 | 1674.29 / 1674.18 / 1681.25 | 771.889 / 775.486 / 775.880 |
| 数组 Euler | 6347.56 / 6327.92 / 6408.55 | 5962.62 / 6075.31 / 6050.31 |
| Lookup | 158.666 / 163.286 / 159.032 | 200.754 / 203.078 / 198.919 |
| 时间输入 | 487.316 / 479.882 / 488.081 | 520.619 / 535.685 / 526.081 |
| 宏 | 217.570 / 221.280 / 217.788 | 273.232 / 277.270 / 273.647 |

输出栈工具的 Euler ns/步：

| 场景 | 基线三轮 | 首轮三轮 |
| --- | --- | --- |
| 无输出宏 | 283.635 / 282.930 / 283.865 | 332.694 / 337.573 / 342.315 |
| 带输出宏 | 325.769 / 323.129 / 331.343 | 360.505 / 360.461 / 367.320 |
| DELAYP | 510.743 / 521.209 / 512.513 | 528.200 / 536.850 / 537.313 |

因此不能宣称整体优化完成。Stock/RK4 收益明确，但纯代数、Lookup、时间输入和宏回退需要进一步定位；保留全部轮次，不用主场景收益掩盖这些结果。

回退场景均没有 Stock。代码与调用路径审查发现首轮 `netRates()` 在 bindings 为空时仍于每个求值点 `resize()` 一张完整 rates 表；旧空 QHash 不分配。该工作对无 Stock 模型完全没有用途，已在下一轮前改为空 bindings 直接返回。它是首轮实现引入的冗余，不作为最终收益的一部分。

## 10. 修正后结果

修正空 Stock rates 分配后，核心测试仍为 36+31 项通过，所有 checksum 不变。三轮总 ms 对比：

| 场景 | 基线均值 | 修正后三轮 | 修正后均值 | 均值变化 |
| --- | ---: | --- | ---: | ---: |
| Euler | 432.358 | 264.749 / 251.724 / 250.899 | 255.791 | -40.8% |
| RK4 | 1676.573 | 785.574 / 803.431 / 793.394 | 794.133 | -52.6% |
| 数组 Euler | 6361.343 | 6051.87 / 6119.91 / 6056.01 | 6075.997 | -4.5% |
| Lookup | 160.328 | 154.710 / 158.289 / 157.599 | 156.866 | -2.2% |
| 时间输入 | 485.093 | 474.572 / 488.405 / 491.091 | 484.689 | -0.1% |
| 宏 | 218.879 | 221.406 / 228.688 / 221.939 | 224.011 | +2.3% |

输出参数工具 Euler ns/步：

| 场景 | 基线均值 | 修正后三轮 | 修正后均值 | 均值变化 |
| --- | ---: | --- | ---: | ---: |
| 无输出宏 | 283.477 | 282.022 / 284.909 / 274.565 | 280.499 | -1.0% |
| 带输出宏 | 326.747 | 312.759 / 317.253 / 318.776 | 316.263 | -3.2% |
| DELAYP | 514.822 | 495.591 / 493.874 / 499.303 | 496.556 | -3.5% |

修正后无输出宏每轮 7000 次分配，带输出宏 10000 次，均少于基线的 11000/14000 次；累计分配字节不是驻留内存。主宏场景仍有约 2.3% 均值回退，保留该结果，不选择性省略；其规模不足以支持继续增加代码布局特判。其它辅助表审查未发现同类无条件分配：Delay rates 先检查实际状态，Integrated/Cached/Delay 的零 slot resize 不分配。

Release 和 Debug 均已构建 `all-test-targets all-profile-targets`，CTest 各 17/17 通过（XMILE corpus 按默认 OFF）。Debug 的 initialized/Q_ASSERT 检查全部通过，未发现先写后读或阶段布局违例。

# DELAY BATCH 设计与实施计划

## 1. 范围与依据

实现 `DELAY_BATCH(input, bsize, btime, inibatch, initime, inibacklog)` 的标量、数组、宏实例、Euler/RK4 和 QDS 持久化。协议依据为[官方函数说明](https://www.vensim.com/documentation/fn_delay_batch.html)和[批次延迟建模说明](https://www.vensim.com/documentation/mgu09_batch_delays.html)。PLE/PySD 不支持，不伪造外部结果对照。

本阶段不实现 Conveyor 查询、QUEUE ATTRIB 或其它批次函数。

## 2. 状态与数值协议

每个调用点、每个数组元素保存：

- `backlog`：尚未开批的物料量；
- `activeAmount`：当前在制批次量，零表示无在制批次；
- `completionTime`：当前批次的完成时间；
- `outputAmount`：当前 DT 应输出的事件量；
- `initialized`：初始化标记。

初始时 `backlog=inibacklog`；`inibatch>0` 时建立 `activeAmount=inibatch`、`completionTime=initime`。`inibatch=0` 表示无初始在制批次，initime 不建立事件。

每个时间边界按以下顺序处理：

1. 清除上一 DT 的 `outputAmount`。
2. 若初始/当前在制批次的 `completionTime<=Time`，把 activeAmount 加入 outputAmount 并清除在制状态。
3. 若无在制批次且 `backlog>=bsize`，从 backlog 减去 bsize，以当前 bsize 开批，并记录 `completionTime=Time+btime`。
4. btime 为零时重复完成/开批，直到 backlog 不足；非零 btime 同时最多一个批次。

初始化在 INITIAL TIME 执行上述边界处理，因此初始 backlog 可以立即开批。每个完整 DT 提交时只以本 DT 起始阶段的 input 累积 `backlog += input*DT`；下一实际步开始时再读取该时刻的 bsize/btime 并执行边界处理。剩余 backlog 保留，不向在制批次补足或收取超过 bsize 的量。完成/开批不得在上一 DT 末尾提前使用旧参数。

输出是流率脉冲：`outputRate=outputAmount/DT`。这样 Euler 和 RK4 中一个 DT 的积分都恰好释放 outputAmount；outputAmount 在 DT 内冻结，RK 中间阶段不推进状态。最终缩短的 DT 使用实际 DT 计算脉冲高度。

时间比较只允许浮点容差，事件完成后立即清除，不能重复输出。input/bsize/btime 必须有限，bsize>0、btime>=0；初始批次和 backlog 必须有限且非负，initime 必须有限。负 input 只按代数值累积，不赋予额外“反向批次”语义，也不把 backlog 静默截断为零。

## 3. 节点、存储与依赖

不新增 NodeType。DELAY BATCH 属于既有 `QueueStateNode/Plan` 的离散实体协议，新增 `QueueStateKind::DelayBatch`。FIFO 的年龄分箱和批次状态字段分离；批次不使用 Lookup profile、年龄内容或连续 Level，也不复用 Delay/Conveyor。

`QueueRunState` 增加批次专用 `DelayBatchState` 数组，按既有 `plan.base+flat` 寻址。Plan 只描述调用点、布局和状态槽；Run 各自持有可变状态，多个 Run 和历史 Run 不共享。

依赖规格：

| 参数 | 阶段 |
| --- | --- |
| input | Commit |
| bsize、btime | Caller（初始化及当前实际步） |
| inibatch、initime、inibacklog | Initialization |

bsize/btime 在实际步边界参与完成和开批，必须保留当前求值依赖，确保读取的是本时刻已经求值的参数。outputAmount 仍是 StoredState；只在初始化和实际 Euler/RK 第一步处理事件，中间阶段只读，不启用 Delay output/sample 拆分调度。

DELAY BATCH 必须是整个右端公式，与 FIFO/Conveyor 一样避免一个变量公式里隐式创建多个不可独立调度的同类状态。宏展开后每个静态调用实例仍有独立状态。

## 4. 验证

正式 Qt Test 覆盖：

- 初始在制批次立即/延迟完成、初始 backlog 立即开批、超额 backlog 保留；
- 固定输入的开批/完成时间、脉冲高度与 INTEG 物料守恒；
- bsize/btime 变化时开批捕获语义、单批次互斥、零 btime；
- Euler/RK4 中间阶段不重复推进，SAVEPER 与实际 DT；
- 数组逐元素参数和独立状态、宏多实例、多个 Run 隔离；
- 非法参数、嵌套位置、反馈依赖、QDS 往返；
- 使用官方事件规则推导的黄金序列，不声称 PySD/PLE 验证。

## 5. Profile 与验收

新增可重复 Release `profile-delay-batch`，记录 Euler/RK4/数组的编译和运行耗时、每步耗时、状态数和 checksum；检查 input/bsize/btime 每完整 DT 只求值一次、RK 中间阶段不重复推进批次、无重复的数组状态内容组装。

完成后依次执行 Release、Debug 的 all-test-targets 和 CTest，随后自我审核并停止；未经当前功能审核不提交、合并或推送。

## 6. 验证结果

- 专项 Qt Test 9/9 通过，黄金序列、守恒、时变参数、数组、宏、反馈和 QDS 往返均通过。
- Release 与 Debug 全量回归均为 22/22 通过。
- `profile-delay-batch 100 1000 16`：Euler 89.037 ms、RK4 291.139 ms、数组 6319.27 ms；checksum 分别为 100、100、13600。详见 [DELAY BATCH Profile](../profile/delay-batch.md)。
- 当前未提交、合并或推送，等待本功能审核。

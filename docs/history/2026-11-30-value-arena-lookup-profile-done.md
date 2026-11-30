# ValueArena Lookup 回退分析计划

创建时间：2026-11-30 08:53:14 +0800

分支：`profile/value-arena-lookup`，基于实验提交 `58661c7`。基线 worktree 使用 `5ec5ddf`，位于 `/r/qds-lookup-baseline`。本阶段只分析和测量，不修改生产代码。

## 1. 问题

ValueArena 实验中 Lookup 三轮均值由 155.502 ms 增至 161.703 ms，约 +4.0%；无输出宏和时间输入没有同等回退。Lookup 公式 `"Rate Table"(TIME)` 不读取模型变量，也不使用宏参数栈，因此不能未经测量就归因于 ValueSlot 条目分派。

## 2. 对照场景

使用相同 LookupDefinition、1000 步、1000 次 Run 和 checksum，分别测量：

- `lookup`：output = `"Rate Table"(TIME)`；
- `time`：output = `TIME`，用于隔离普通状态写入/采样；
- `state_read`：input = `TIME`、output = `input`，增加一次全局状态读取；
- `array_lookup`（如需要）：隔离数组/分配，不与标量混比。

记录总 ms、ns/步、checksum、分配次数和累计分配字节。候选与基线使用同一个 profile 源码和 Release 配置，至少三轮交替。

## 3. 第二视角

比较两版 Evaluator::lookup/evaluate 的符号和反汇编，确认是否因 Evaluation.cpp 扩大导致内联或代码布局变化。必要时使用独立 gprof 构建，但不将 `-pg` 时间与 Release 混比。

## 4. 停止边界

只报告根因及是否属于 ValueArena 的结构成本。若需要修改生产代码，先另写优化方案并获得确认。完成后删除基线 worktree/专用构建目录，保留正式 profile 工具、结果和文档；不提交、合并或推送。

## 5. 实测结果与根因

两版均没有独立 `Evaluator::lookup()` 符号，Lookup 仍内联；候选 `Evaluator::evaluate()` 体积也未增加。不是失去内联。

新增 `profile-lookup-state 1000 1000`，五轮交替均值：

| 场景 | 基线 ns/步 | 候选 ns/步 | 变化 |
| --- | ---: | ---: | ---: |
| Lookup | 158.121 | 166.227 | +5.1% |
| TIME 写入 | 147.485 | 153.472 | +4.1% |
| 全局状态读取 | 208.094 | 211.106 | +1.4% |

所有 checksum 均为 10。基线 Lookup 每次 Run 的分配约 120 字节；候选约 2.402 MB，TIME 场景也从每次 32 字节增至约 2.400 MB。候选在 configureGlobals 时把全局区和固定容量局部区一次性分配，即使 Lookup/TIME 完全没有局部 Value，仍支付大容量分配成本。

因此首轮怀疑集中在固定局部区分配，但当时尚未证明因果，需要继续分层测量。

## 6. 分层与零步验证

在同一工具中增加 LookupDefinition、通用 Lookup/Time 公式和 StateReference 直接测量。五轮中 LookupDefinition 两版均约 3.1 ns/次；通用 Lookup/Time 公式及状态引用没有回退，差异只在完整 Runner。

把步数从 1000 增至 10000 后，候选 Lookup/Time/StateRead 反而约快 1.5–2.4%，说明差异主要在每次 Run 的建立/销毁，而非每步 Lookup 计算。

零步 Run 进一步定量：Lookup 基线每次约 1.29 µs，候选约 8.86 µs，增加约 7.6 µs；1000 步摊薄约 7.6 ns/步，与观测回退一致。仅将候选局部容量探针设为 0 后，零步 Lookup 立即恢复到约 1.30 µs。由此才确认大块固定局部区分配的因果，而非仅凭分配量猜测。

## 7. 最终修正

评审进一步确认无需首次使用时搬迁：编译 Plan 时已知道是否存在内部局部变量。SimulationPlan 现在携带 localValueCapacity；无内部局部变量时为 0，Run 只分配全局区。有内部变量时才按配置容量一次分配全局+局部区。统一绝对 ValueSlot 不变，输出 alias 和直接输入条目不触发局部区分配。

该方案保留统一 slot，且没有运行期扩展或重定位。修正后的五轮 Lookup/Time/StateRead 与三轮宏输出对照另行记录。

## 8. 修正后结果

五轮均值：

| 场景 | 基线 ns/步 | 修正后 ns/步 | 变化 |
| --- | ---: | ---: | ---: |
| Lookup | 158.725 | 151.287 | -4.7% |
| TIME | 145.953 | 138.688 | -5.0% |
| StateRead | 204.099 | 194.801 | -4.6% |

三轮输出参数工具均值：

| 场景 | 基线 ns/步 | 修正后 ns/步 | 变化 |
| --- | ---: | ---: | ---: |
| 无输出宏 Euler | 275.280 | 261.706 | -4.9% |
| 带输出宏 Euler | 305.580 | 289.943 | -5.1% |
| DELAYP Euler | 477.320 | 463.088 | -3.0% |
| 无输出宏 RK4 | 897.891 | 755.444 | -15.9% |

所有 checksum 不变。修正后无局部模型的分配字节已不再包含固定局部区。核心仿真 36 项和求值 31 项通过。结论由最初的“相关但未证明”修正为：分层、零步和容量归零共同证明 eager 固定局部区是回退根因；编译期按 Plan 需要设置容量可以消除它。最终 Release 与 Debug 全量 CTest 均 17/17 通过。

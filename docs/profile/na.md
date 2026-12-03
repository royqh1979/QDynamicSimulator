# NA 求值与广播 Profile

状态：语义和双配置回归通过；标量 NA 检查的小幅性能成本及同场景对照已审核。

## 场景与命令

```bash
profile-builtins.exe 10000 16
profile-builtins.exe 10000 4
profile-array.exe 10000 16
profile-integrated-state.exe 100 1000 16 integral
```

基线为独立 master worktree 的 `1ceae8e`，候选为 `feature/na-evaluation-performance` 最终工作区。最终计时使用 10000 次迭代、10 轮基线/候选交错测量并比较中位数；gprof 使用相同 10000 次工作负载检查调用分布，不使用插桩耗时评价生产性能。

## 已消除的问题

- 初版 `containsMissingValue` 非内联调用达到 1.38 亿次，其中内置参数检查 8400 万次、二元运算 5400 万次。
- 初版数组预扫描已删除；标量 NA 广播在 `broadcast()` 拒绝，标量—数组不会绕过广播生成 NA 结果数组。
- 后续标量检查归入 `elementwise` 快速路径。二元入口只取得一次标量指针，任一侧为 double 时完成一次 NA 判断，再通过 `std::get<ArrayValue>` 复用数组引用；后续分支不重复判断。
- `broadcast()`、一元 `elementwise`、`ensurePlanShape()` 和维度推导只取得一次 `arrayOf`，不在 `get_if`/`arrayOf` 之间重复查询类型。
- 修改后的 gprof 和反汇编不再包含独立 `containsMissingValue` 调用或符号。
- 其它主要 gprof 热点为既有的 `QVector<double>::detach`、条件结果组装和 `QArrayData::allocate`，不是 NA 新增热点。

## 最终计时

以下为 `checked-*-r1..r10` 的中位数，单位 ms/10000 次。

| 场景 | master | 候选 | 变化 |
| --- | ---: | ---: | ---: |
| hyperbolic_scalar，16 | 2.0640 | 2.1446 | +3.91% |
| hyperbolic_scalar，4 | 2.0538 | 2.1693 | +5.63% |
| gamma_ln_scalar，16 | 0.7873 | 0.7940 | +0.85% |
| gamma_ln_scalar，4 | 0.7939 | 0.7798 | -1.78% |
| safe_division_scalar，16 | 3.6035 | 3.7946 | +5.30% |
| safe_division_scalar，4 | 3.5892 | 3.8585 | +7.50% |
| array_aggregation，16 | 5.6046 | 5.8026 | +3.53% |
| array_aggregation，4 | 5.5793 | 5.5923 | +0.23% |

NA 等值场景 `na_equality` 的候选耗时为 3.2122 ms（16 元素）和 2.8775 ms（4 元素），checksum 为 0，每次求值只读取输入一次。

数组场景：

| 场景 | master | 候选 | 变化 |
| --- | ---: | ---: | ---: |
| array_identity | 1.0126 | 0.9225 | -8.90% |
| array_expanded_macro_nested_16 | 72.4911 | 71.3949 | -1.51% |
| array_broadcast | 3.5332 | 3.5038 | -0.83% |
| array_binary_same | 5.0473 | 5.0238 | -0.46% |
| array_subscript | 1.9150 | 1.8144 | -5.25% |
| array_binary_reordered | 41.6254 | 41.0325 | -1.42% |

基础 INTEG 多轮对照未见稳定回退。最终 Release、Debug 全量 CTest 均为 23/23。

## 结论与保留事项

数组预扫描、非内联辅助调用和重复类型查询已消除。标量 NA 比较本身仍有成本，最终 `safe_division_scalar` 约 +5–8%，因此不能宣称全部场景低于 3%。该残余成本已明确记录并审核，不继续用局部补丁追逐微小波动。

原始数据、基线 worktree 和插桩构建保留在 `/r/profile-na/`、`/r/qds-na-baseline`、`/r/build-qds-na-gprof`。实施过程见 [NA 求值检查性能计划](../history/2026-12-02-na-evaluation-performance-done.md)。后续二元专项消融见 [Safe Division 标量回退专项分析](safe-division.md)。

## Delay / IntegratedState NA 输入边界

`test-simulation --suite=TestSimulation stateNaBoundaries` 覆盖 DELAY1 的 input/time/init、DELAY N 阶数、INTEG rate/init、FORECAST input/averageTime/horizon、TREND input/averageTime/initialTrend、NPV/NPVE 的 stream/rate/init/factor，以及数组中的 NA。所有场景在写入状态前明确失败；INITIAL 与 PREVIOUS 的纯缓存 NA 历史仍保持。

无 NA Release profile 两轮：

| 场景 | 第 1 轮 ms | 第 2 轮 ms | checksum/分配 |
| --- | ---: | ---: | --- |
| material_n_array | 497.4321 | 482.5698 | 相同 |
| information_n_array | 398.6051 | 404.7727 | 相同 |
| 标量 INTEG Euler | 45.7871 | 46.7992 | 相同 |
| 16 元素 INTEG Euler | 433.0922 | 436.5787 | 相同 |

命令分别为 `profile-delay.exe 100 1000 16` 和 `profile-integrated-state.exe 100 1000 16`。相对同环境基线没有超过 3% 的稳定 INTEG 回退；Delay 波动不构成稳定回退，所有运行期分配数和字节保持原值。

最终 Release 与 Debug 均构建 `all-test-targets`，CTest 各 31/31 通过；`git diff --check` 通过。

## Queue / Conveyor / DELAY BATCH NA 输入边界

`test-state-functions --suite=TestQueueState naBoundaries`、`test-state-functions --suite=TestConveyor diagnostics` 和 `test-state-functions --suite=TestDelayBatch diagnostics` 覆盖流量、初始量、年龄范围、quant、Conveyor input/time/leak/init 和 DELAY BATCH 全部数值参数。NA 均在写入状态前失败；QUEUE AGE IN RANGE 双侧 NA 仍返回全部队列数量。

无 NA Release profile 两轮：

| 场景 | 第 1 轮 run ms | 第 2 轮 run ms | checksum |
| --- | ---: | ---: | --- |
| queue_euler | 228.785 | 230.475 | 14 |
| conveyor_euler | 81.6081 | 82.2662 | 9.84159 |
| delay_batch_euler | 92.9979 | 93.5511 | 100 |

命令分别为 `profile-queue-state.exe 100 1000 16`、`profile-conveyor.exe 100 1000 16` 和 `profile-delay-batch.exe 100 1000 16`。数组、RK4 与 Euler checksum 均保持，未观察到异常回退。

最终 Release 与 Debug 均构建 `all-test-targets`，CTest 各 31/31 通过；`git diff --check` 通过。

## CachedValue NA 边界

`test-simulation --suite=TestSimulation cachedValueNaBoundaries` 覆盖 INITIAL、REINITIAL、PREVIOUS 和 SAMPLE IF TRUE 的 NA 输入/初始值保留，以及标量、数组、Euler/RK4 的 NA 条件失败和已完成历史前缀。条件检查复用 SAMPLE IF TRUE 原有写入前扫描，不增加条件、input 或 initial 的求值次数。

无 NA Release profile 使用 `profile-builtins.exe 10000 16`；基线为生产代码修改前同分支工作区，候选连续运行两轮：

| 场景 | 基线 ms | 候选第 1 轮 ms | 候选第 2 轮 ms | checksum |
| --- | ---: | ---: | ---: | --- |
| sample_hold_scalar | 0.4782 | 0.4371 | 0.4435 | -1 |
| sample_update_scalar | 0.7275 | 0.6771 | 0.6408 | 3 |
| sample_hold_array | 7.8010 | 7.0349 | 7.0098 | -16 |
| sample_update_array | 13.3223 | 12.2185 | 12.0941 | 48 |

标量条件读取每轮均为 10000 次，数组为 160000 次；update 的 input 读取分别保持 10000/160000 次，hold 的 input 读取保持 0，initial 均无运行期重复读取。所有 checksum 与基线一致，两轮未见异常回退。

最终 Release 与 Debug 均构建 `all-test-targets`，CTest 各 31/31 通过；`git diff --check` 通过。

## ArrayShift NA 边界

`test-state-functions --suite=TestArrayShift naBoundaries` 覆盖 SHIFT IF TRUE 的 cond/size/accum/inval、数组部分失败、NA 下标、实际移动区间含 NA、未选中区间保留 NA，以及 Euler/RK4 失败前缀。目标区间使用 const 引用完成 NA 检查后才触发 COW；当前 DT 失败时不发布部分移动结果。

无 NA Release profile 使用 `profile-array-shift.exe 100 1000 16`；基线为生产代码修改前同分支工作区，候选连续运行两轮：

| 场景 | 基线 run ms | 候选第 1 轮 ms | 候选第 2 轮 ms | checksum |
| --- | ---: | ---: | ---: | --- |
| array_shift_euler | 77.3194 | 74.2527 | 75.7846 | 9 |
| array_shift_rk4 | 196.451 | 211.924 | 203.444 | 9 |
| array_shift_outer | 699.314 | 734.283 | 723.494 | 144 |
| array_shift_subscript | 850.586 | 868.154 | 893.682 | 144 |

每 Run 的实际移动批次仍分别为 1000/1000/16000/16000。Euler 分配保持 200379 次/8025008 字节，标量 RK4 保持 900310 次/36023344 字节，两个 16 组场景均保持 1300610 次/52035344 字节。所有 checksum、分配计数和移动次数不变。候选耗时相对单次新取基线约有 2–8% 波动，与新增逐 cohort NA 判断相符，仍处于 [SHIFT IF TRUE Profile](array-shift.md) 的既有结果范围；不宣称该边界检查零成本。

最终 Release 与 Debug 均构建 `all-test-targets`，CTest 各 31/31 通过；`git diff --check` 通过。

# 依赖阶段与循环处理验证及 Profile

复审说明：本文保留首轮旧实现的测量和当时测试预期，不作为当前正确性边界。后续完整参考序列验证已证明 ACTIVE INITIAL + SMOOTH 示例可以静态调度，A、S 与 PySD 全精度结果误差均为 0；`unsupported-runtime-scheduling` 属于待修正漏判。目标协议见 [状态函数依赖审计与静态执行图设计](../design/stateful-dependencies.md)。

## 验证

测试矩阵覆盖：普通无环、当前期代数环、IF 依赖相同/不同、数字常量条件、动态条件、单分支有环、ACTIVE INITIAL 普通模型、ACTIVE INITIAL+SMOOTH 调度拒绝，以及 ACTIVE INITIAL 非循环 Delay。

`unsupported-conditional-dependencies` 只用于 THEN/ELSE 语法依赖集合不同；数字 0/1 不在依赖编译阶段选分支，未来若实现字面条件消除，应属于独立优化器。`unsupported-runtime-scheduling` 用于 ACTIVE INITIAL 通过 Delay 变量反馈到自身的场景，不拒绝普通非循环 Delay。

首轮全量回归发现旧测试仍期待运行期 `incompatible-array-value` 或普通 Failed；这些场景按新协议改为编译期诊断，保留原依赖结构，没有删除场景或修改生产实现来迎合测试。最终 Release 和 Debug 均为 18/18。

## Profile

复用标准 Release 工具：

```bash
profile-simulation.exe 1000
profile-builtins.exe 100000 16
```

两轮 `simulation_compile` 分别为 5.3738 / 5.7117 µs；Euler 为 194.682 / 207.383 ms，RK4 为 571.604 / 587.715 ms，checksum 与既有基线一致。编译期新增 Delay 依赖表和 IF 集合比较，运行期没有新建依赖图、条件重排或 DT 内重复求值。

`active_initial_runtime` 为 96.968 ns/轮、input_reads=1，无缓存分配或额外历史状态。当前只记录结果，不把不同系统负载下的微小变化归因于依赖检查。

## 阶段 1：静态依赖规格与独立分析器

工具：`tests/profile/DependencyAnalysisProfile.cpp`，目标 `profile-dependency-analysis`。基线为 `d259e38` 的独立 Release 构建；当前与基线均使用同一 MinGW GCC 8.1.0、Qt 5.15.18 静态 Release 环境，直接运行可执行文件。每轮 10,000 次完整编译/依赖分析，既有 `profile-simulation` 每轮 1,000 次。

```bash
profile-dependency-analysis.exe 10000
profile-simulation.exe 1000
```

完整编译对比（`simulation_compile`，μs/次）：

| d259e38 基线 | 当前两轮 |
| --- | --- |
| 5.2589 / 5.3649 | 5.3428 / 5.0815 |

当前独立场景的完整编译（ns/次）：

| 场景 | 第 1 轮 | 第 2 轮 | split 标志 |
| --- | ---: | ---: | ---: |
| simple | 3184.77 | 3288.67 | 0 |
| active_initial | 4010.37 | 3923.75 | 0 |
| delay | 3549.59 | 3739.28 | 1 |

独立 DependencyAnalyzer（ns/次，最终两轮）：

| 场景 | 第 1 轮 | 第 2 轮 | Initialization / Evaluation / Rate 引用集合 |
| --- | ---: | ---: | --- |
| simple | 386.71 | 390.50 | 1 / 1 / 0 |
| active_initial | 417.63 | 438.41 | 1 / 1 / 0 |
| forecast | 960.90 | 935.21 | 1 / 1 / 1 |
| delay | 493.55 | 503.04 | 1 / 1 / 0 |

初次 FORECAST 为 990.79–1044.57 ns。分阶段审查发现 Initialization 与 Evaluation 两次根遍历都补收 Rate，导致同一 Rate 参数 AST 重复分析；改为只在外层不是 Initialization 时补收后，依赖集合和 checksum 不变，最终为 935.21–960.90 ns。没有据此扩大到其它优化。

运行期既有 Euler 在基线为 194.624/193.074 ms，当前最终两轮为 201.444/197.023 ms；RK4 基线为 589.298/585.525 ms，当前为 568.781/582.495 ms。Euler 与 RK4 方向不一致，且本轮未改 Runner 求值路径，暂不将波动归因于依赖重构，也未进行运行期优化。全部场景 checksum 保持一致。

基线 worktree 和构建目录暂时保留供复审：`R:/qds-dependency-baseline`、`R:/build-qds-dependency-baseline`；后续决定是否进一步分析后再清理。

## 阶段 2：CachedValue 分阶段依赖

复用 `profile-dependency-analysis 10000`，新增 INITIAL、PREVIOUS、SAMPLE 的完整编译和独立 Bound AST 分析。完整编译各场景包含两个变量，simple/active_initial/delay 只有一个变量，不跨场景直接比较总编译耗时。

| 独立分析场景 | 两轮 ns/analysis | Initialization | Evaluation | Rate | Commit | Scheduling | Runtime/Causes |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| initial | 223.26 / 220.38 | 1 | 0 | 0 | 0 | 0 | 0 |
| previous | 615.18 / 610.59 | 1 | 0 | 0 | 1 | 0 | 1 |
| sample | 547.57 / 542.52 | 1 | 1 | 0 | 0 | 1 | 1 |

PREVIOUS 的 input 仅保留在 Commit 和 Runtime/Causes，Scheduling 为空，因此合法离散反馈不再形成当前期假环。INITIAL 没有运行期或调度引用；SAMPLE 保留 condition/input 当前依赖，initial 不进入运行期。分阶段集合验证了本阶段需要消除的多余边，没有新增运行期图或查表。

完整编译两轮：INITIAL 6672.84/6683.69 ns，PREVIOUS 6668.86/6558.87 ns，SAMPLE 6836.61/6805.66 ns；checksum 分别稳定为 30000、40000、30000。既有 `profile-simulation 1000` 的 `simulation_compile` 为 5.1286 μs，Euler 199.614 ms、RK4 578.403 ms，数值 checksum 与阶段 1 和基线一致；本阶段未改 Runner 状态提交代码。

## 阶段 3：Delay 输出/采样任务拆分

基线为 `fb0669b` 独立 Release 构建，当前与基线均直接运行 `profile-delay 100 1000 16`。所有场景 checksum 一致；新增 `active_circular` 仅当前支持，不与基线比较。

首次拆分后，数组 `new/Run` 由基线 200600 增至 300700，原因是 sample 在写输入后再次组装主返回和管线数组。runtime sample-only 已改为只写状态输入，跳过主返回、管线写回和输出数组分配，数组分配恢复为 200600。下表为修正后的两轮：

| 场景 | fb0669b 运行 ms | 当前两轮运行 ms | 分配是否一致 |
| --- | ---: | ---: | --- |
| material_n | 60.8462 | 72.5821 / 72.3601 | 是 |
| information_n | 51.8710 | 63.3201 / 64.3503 | 是 |
| material_n_rk4 | 139.9703 | 185.8105 / 186.7789 | 是 |
| fixed | 53.7721 | 62.6948 / 62.7751 | 是 |
| continuous_delay3_rk4 | 144.3612 | 188.6363 / 188.6985 | 是 |
| material_n_array | 461.1241 | 469.8327 / 472.8370 | 是 |
| information_n_array | 384.9158 | 394.6039 / 388.8736 | 是 |

标量运行仍有约 15–30% 的额外开销，数组约 2%。剩余原因是输出与采样分别调用和遍历，而非重复分配。尚未进行相邻任务融合或其它运行期优化；是否值得为该协议成本继续做独立优化，留待评审决定。

独立 DependencyAnalyzer 的 Delay 场景由阶段 2 的约 490–503 ns 增至 1182.26/1185.61 ns，增加的是阶段参数分离、采样任务登记和初始化依赖分析；`delay_samples=1`、非循环 Delay 的 `delay_init=0`，ACTIVE INITIAL active 内 Delay 使用独立初始化任务。绝对增量约 0.68 μs/次，不用运行期数据掩盖编译成本。

`active_circular` 首轮 Euler/RK4 为 58.6882/237.4692 ms，第二轮为 72.1216/281.4183 ms，负载波动明显，不作为稳定性能结论。其 Euler 全序列、RK4 解析解和 checksum 均通过正确性验证。

## 阶段 4：清理与最终标准 Release 复核

旧依赖收集、ACTIVE INITIAL 专用 Delay 拒绝和运行期融合辅助容器均已清除。最终标准 Release（无 gprof、无 rdtsc 插桩）执行 `profile-delay 100 1000 16`，主要结果为：material_n 61.4470 ms、information_n 52.9992 ms、continuous_delay3_rk4 155.5979 ms；material_n_array 460.4350 ms、information_n_array 368.6765 ms。ACTIVE INITIAL + SMOOTH Euler/RK4 为 52.6723/217.1789 ms。全部 checksum 与基线一致，数组分配保持 200600。

独立 DependencyAnalyzer 最终数据：simple 409.25 ns、ACTIVE INITIAL 541.92 ns、FORECAST 981.70 ns、Delay 1247.65 ns、INITIAL 237.59 ns、PREVIOUS 737.09 ns、SAMPLE 558.59 ns。Delay 的采样任务数为 1，非循环 Delay 的独立初始化任务数为 0；没有新增运行期图查询。最终不再进行额外优化。

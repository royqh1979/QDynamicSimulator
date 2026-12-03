# Data 原始序列与取数 Profile

## 工具与场景

工具为 `tests/profile/DataProfile.cpp`，目标 `profile-data`：

```bash
profile-data.exe 10000
```

每个场景使用 64 个严格递增的时间点、10000 次读取，分别覆盖 Interpolate、HoldBackward、LookForward、Raw 和 16 元素数组插值。工具输出总耗时、ns/iteration、checksum、分配次数和分配字节，并使用独立朴素查找与线性插值对照每次结果。

## 最终十轮中位数

| 场景 | 总耗时 ms | ns/次 | 分配次数 | 分配字节 |
| --- | ---: | ---: | ---: | ---: |
| interpolate | 0.09335 | 9.335 | 1 | 24 |
| hold_backward | 0.08620 | 8.620 | 0 | 0 |
| look_forward | 0.08610 | 8.610 | 0 | 0 |
| raw | 0.06680 | 6.680 | 0 | 0 |
| array_interpolate | 0.85295 | 85.295 | 14766 | 590640 |

标量 interpolate 的一次 24 字节分配来自结果输出流，不是 Data 热路径。数组插值仅在需要产生新数组时分配，精确样本读取不复制底层数组，也不逐次深拷贝 DataSeries。DIRECT 数组支持后，无缺失插值会检查相邻锚点是否含 NA；只有含 NA 时才进入逐元素有效样本查找，相关成本见末节。

## 派生 DataCompiler

`derived_compile` 使用两个 64 点原始序列，以及普通派生、链式派生、TIME SHIFT、CUMULATE 和 X IF MISSING。三轮中位数为 1390.831 ms/10000 次完整编译，即 139083.1 ns/次；checksum 为 8320，分配 4100000 次、377200000 字节。原始结果为 `/r/profile-data-derived-r1.txt` 至 `r3.txt`。

## 结论

首版采用二分定位和局部缺失跳过，没有证据需要增加运行期游标、名称查找或额外缓存。原始输出保留为 `/r/profile-data-r1.txt` 至 `r10.txt`；DataPlan、Euler/RK4、Run 隔离、派生 DAG 和 QDS/MDL 正确性由正式测试覆盖。

## GET DATA 查询

同一 `profile-data.exe 10000` 工具新增 64 点标量序列的直接查询和完整 Run 对照。直接查询每轮执行 10000 次；`bound_*_run` 每轮执行 10000 个 Run，每个 Run 含 64 个 DT。最终结果取三轮中位数，原始输出为 `/r/profile-data-get-data-final-r1.txt` 至 `r3.txt`。

| 直接查询 | 总耗时 ms/10000 次 | ns/次 |
| --- | ---: | ---: |
| AT TIME | 0.0756 | 7.560 |
| BETWEEN TIMES | 0.0995 | 9.950 |
| FIRST TIME | 0.0232 | 2.320 |
| LAST TIME | 0.0251 | 2.510 |
| TOTAL POINTS | 0.4677 | 46.770 |
| MIN | 0.5776 | 57.760 |
| MAX | 0.5786 | 57.860 |
| MEAN | 0.5535 | 55.350 |
| MEDIAN | 2.3093 | 230.930 |
| STDV | 2.1112 | 211.120 |

MEDIAN 每次形成并排序一个 QVector，复杂度为 O(n log n)；STDV 使用 Welford 单遍样本方差。其它统计只做区间定位和单遍扫描，不建立隐藏缓存。工具的全局 `new/new[]` 计数不包括 Qt 容器可能使用的 malloc，因此不能由计数 0 推断 MEDIAN 没有分配。

| 完整 Run 场景 | 总耗时 ms/10000 Run | μs/Run |
| --- | ---: | ---: |
| 普通 Data 引用 | 186.4030 | 18.6403 |
| 动态 BETWEEN TIMES | 224.0065 | 22.4007 |

该微基准中动态查询使 64 步 Run 总耗时增加约 20.2%，差值约 3.760 μs/Run，即每次查询连参数求值、绑定分派和算法约增加 58.8 ns；两种场景的 checksum 和工具分配计数一致。这不是普通模型 20% 回退，也不据此进行优化。官方建议的 INITIAL 使用方式及动态语义均由正式测试覆盖。

### 基础仿真基线对照

以 master `7b208f3` 的独立 Release worktree 为基线，当前分支使用相同编译环境，交替执行三轮 `profile-simulation 1000`。原始文件为 `/r/get-data-baseline-simulation-r1.txt` 至 `r3.txt` 和 `/r/get-data-candidate-simulation-r1.txt` 至 `r3.txt`。

| 场景 | 基线中位数 ms | 当前中位数 ms | 变化 |
| --- | ---: | ---: | ---: |
| 标量 Euler | 290.702 | 294.403 | +1.27% |
| 标量 RK4 | 763.389 | 764.575 | +0.16% |
| 16 元素数组 Euler | 2322.650 | 2343.890 | +0.91% |

所有 checksum 一致，基础标量/数组 INTEG 没有超过 3% 的回退。派生 DataCompiler 的三轮结果为 1369.307、1361.278、1360.991 ms/10000 次，checksum 均为 8320，分配计数均为 4100000；本功能没有修改其普通派生算法，不用早期系统负载不同的轮次宣称编译收益。

## DIRECT 数组与部分 NA 采样

`test-simulation --suite=TestSimulation dataVariables` 覆盖部分元素 NA 的 Interpolate/HoldBackward/LookForward、精确点和 Raw；`test-io --suite=TestExternalData directArraysAndMissingValues` 覆盖 DIRECT 横纵数组及逐元素插值。初版无缺失插值出现约 9–19% 回退，因此建立 [数组插值 NA 检查性能计划](../history/2026-12-03-data-array-interpolate-na-check-done.md)。

最终对照使用 `profile-data.exe 100000`、64 点、16 元素，保留功能前、回归提交和优化候选的交错及反向顺序轮次：

| 实现 | 总耗时中位数 ms/100000 次 | ns/次中位数 | 相对功能前 |
| --- | ---: | ---: | ---: |
| 功能前 master | 8.6592 | 86.592 | — |
| `ded70d3` 锚点预扫描 | 10.2602 | 102.602 | +18.49% |
| 单次遍历检查候选 | 9.9432 | 99.432 | +14.83% |
| DataSeries 不可变缺失元数据 | 8.9421 | 89.421 | +3.27% |

最终版在 DataSeries 创建时确定 `hasMissingArrayElements`；无缺失序列进入原始插值实现，含缺失序列才使用检查版插值和逐元素锚点查找。最终比回归提交降低约 12.8%，反向顺序两轮与功能前的差约 0.5–2.0%。所有轮次 checksum 均为 645.5992，分配均为 147660 次/5906400 字节；残余约 3.3% 不再用局部改动追逐。

最终 Release 与 Debug 均构建 `all-test-targets`，CTest 各 31/31 通过；`git diff --check` 通过。

## 数组 AT TIME / BETWEEN TIMES 查询

`test-simulation --suite=TestDataQueries arrayAtTimeAndBetweenTimes` 覆盖精确点、缺失点、NA time、部分 NA 数组、三种 between 模式、范围外、空数组序列及 Euler/RK4；其它数组统计继续由 `diagnostics` 验证拒绝。DataQueryNode 保存输入布局，空结果直接构造同布局全 NA 数组，不经过通用 NA 广播。

`profile-data.exe 10000` 新增 64 点、16 元素数组直接查询，两轮结果为：

| 场景 | 第 1 轮 ms | 第 2 轮 ms | ns/次第 2 轮 | checksum | 分配 |
| --- | ---: | ---: | ---: | ---: | --- |
| array_at_time | 0.1318 | 0.1315 | 13.150 | 639.3856 | 0 次/0 字节 |
| array_between_times | 0.9428 | 0.8718 | 87.180 | 634.3120 | 7490 次/299600 字节 |

AT TIME 只读共享数组，无结果分配；BETWEEN 仅在非精确插值时创建结果数组。工具使用既有独立 referenceSample 对照全部结果。既有标量查询、数组插值和 Run checksum 未见异常。

最终 Release 与 Debug 均构建 `all-test-targets`，CTest 各 31/31 通过；`git diff --check` 通过。

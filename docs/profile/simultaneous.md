# SIMULTANEOUS 迭代任务组 Profile

## 工具与不变量

工具为 `tests/profile/SimultaneousProfile.cpp`，目标 `profile-simultaneous`：

```bash
profile-simultaneous.exe 100 1000
```

每个场景编译 100 次、执行 100 个 Run，每个 Run 1000 个 DT。直接组为 `x=SIMULTANEOUS(x/2+1,0)`，间接组为 `x=SIMULTANEOUS(y+1,0)`、`y=x*0.5`。输出编译/运行耗时、迭代数、公式求值数、恢复快照数和 checksum。

三轮中位数：

| 场景 | 编译 ms | Run ms | μs/Run | 迭代总数 | 公式求值总数 | 恢复快照 | checksum |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 直接 Euler | 0.8236 | 27.4182 | 274.182 | 103100 | 103100 | 0 | 2 |
| 间接 Euler | 1.0645 | 32.0347 | 320.347 | 103200 | 206400 | 0 | 3 |
| 直接 RK4 | 0.7053 | 77.8390 | 778.390 | 403100 | 403100 | 300000 | 2 |
| 间接 RK4 | 1.0584 | 91.6397 | 916.397 | 403200 | 806400 | 300000 | 3 |

间接组每次迭代的公式求值数是直接组的两倍。RK4 恢复快照为 `100 Run × 1000 DT × 3 中间阶段`，Euler 不分配或恢复快照。原始输出为 `/r/profile-simultaneous-final-r1.txt` 至 `r3.txt`。

## 普通模型优先对照

基线为远程 master `c79eb40` 的独立 Release worktree，当前与基线使用同一 MinGW GCC 8.1.0、Qt 5.15.18 静态 Release，执行 `profile-simulation 1000`。这些模型不含 SIMULTANEOUS，因此不创建组、不分配迭代状态。

五轮中位数：

| 普通模型 | 基线 ms | 当前 ms | 变化 |
| --- | ---: | ---: | ---: |
| 标量 Euler | 291.521 | 288.675 | -0.97% |
| 标量 RK4 | 770.512 | 768.260 | -0.29% |

所有 checksum 一致，没有稳定回退。

数组 Euler 的多个基线轮次出现约 9–10 秒的系统负载，而正常轮约 2.3 秒；该异常在未修改的基线中同样出现，不归因于本功能。正常轮中基线为 2353.63 ms，当前为 2302.78/2296.50/2306.08 ms，没有回退证据，但不据此宣称优化收益。全部原始轮次保留为 `/r/sim-baseline-simulation-r1.txt` 至 `r5.txt` 和 `/r/sim-candidate-simulation-r1.txt` 至 `r5.txt`。

## 正确性覆盖

正式测试覆盖直接/间接不动点、多个独立组、单组多 driver、宏展开、初始化初值、Euler/RK4 快照次数、非收敛 Warning、取消、普通环拒绝和非法嵌套/随机/状态/数组诊断。

官方 SIMULTANEOUS.mdl 的等价模型通过 MDL 导入；每个时间点用独立的残差二分法求不动点并与运行结果比较，误差阈值为 `1e-6`。没有官方输出文件或 PySD 实现可供引用，因此不宣称逐次迭代兼容。

最终 Release 后 Debug 的 all-test-targets 与 CTest 均为 28/28 通过。
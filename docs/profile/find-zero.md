# FIND ZERO 验证与 Profile

## 工具与固定负载

工具为 `tests/profile/FindZeroProfile.cpp`，目标 `profile-find-zero`：

```bash
profile-find-zero.exe 100 1000
```

每个场景编译 100 次并执行 100 个 Run，每个 Run 1000 个 DT。环境为 Windows 11、MinGW GCC 8.1.0、Qt 5.15.18 static Release，直接运行 Release 可执行文件。

- `acyclic`：`x=TIME+2`，普通执行器对照。
- `scalar_method_0/1`：`z=x*x-(TIME+2)^2`，正根为 `TIME+2`；method 0 从上一 DT 解开始，method 1 每次从 1 开始。
- `scalar_rk4_method_0`：同一标量方程使用 RK4。
- `vector_market`：三维供需模型，价格均为 50。
- `batch_vector`：两个独立二维批次，根为 10、20、30、40。

输出包含编译/Run 分阶段耗时、求解数、Broyden 迭代、残差求值、有限差分列、previousTime 恢复、失败数和 checksum。

## 两轮结果

下表列出两轮 Run 总耗时；调用计数两轮完全一致。

| 场景 | Run ms 第 1/2 轮 | Broyden 迭代 | 残差求值 | 有限差分列 | previousTime 恢复 | checksum |
| --- | --- | ---: | ---: | ---: | ---: | --- |
| acyclic | 23.4920 / 22.0212 | 0 | 0 | 0 | 0 | 1002 |
| scalar_method_0 | 253.5749 / 244.5619 | 352000 | 552300 | 100100 | 0 | 约 1002 |
| scalar_method_1 | 465.5843 / 454.7140 | 689700 | 1704900 | 100200 | 0 | 约 1002 |
| scalar_rk4_method_0 | 970.5380 / 949.2261 | 1557600 | 2357900 | 400100 | 300000 | 约 1002 |
| vector_market | 172.3997 / 169.1357 | 100 | 100600 | 300 | 0 | 150 |
| batch_vector | 227.7616 / 223.3872 | 200 | 201000 | 400 | 0 | 100 |

所有场景 failures=0。method 0 相比 method 1 的残差求值减少约 67.6%，Run 耗时减少约 45–46%，直接证明上一 DT 解被复用。RK4 previousTime 恢复为 `100 Run × 1000 DT × 3 中间阶段`，没有跨 DT 或跨阶段复用 Jacobian。

向量和批次模型只在每个 Run 的初始化执行实际 Broyden 步骤；后续 DT 从上一解开始且残差已满足容差，因此残差读取仍存在，但不重复建立 Jacobian。普通无环场景不创建 FIND ZERO 工作区或求解任务。

## 普通模型同环境对照

从功能前 `master` 建立独立 Release worktree，使用相同编译器和 Qt 运行 `profile-simulation.exe 1000`：

| 场景 | 基线 ms | 当前 ms | 变化 |
| --- | ---: | ---: | ---: |
| 标量 Euler | 306.152 | 300.809 | -1.7% |
| 标量 RK4 | 788.829 | 783.262 | -0.7% |
| 数组 Euler | 2346.66 | 2321.18 | -1.1% |
| Lookup | 229.344 | 225.140 | -1.8% |
| 时间函数 | 592.670 | 591.524 | -0.2% |
| 宏 | 282.688 | 274.842 | -2.8% |
| 随机函数 | 818.693 | 821.145 | +0.3% |

所有 checksum 不变，没有稳定普通模型回退。差异不作为本功能性能收益，只用于验证新增任务分派没有造成异常开销。

## 正确性覆盖

`test-state-functions --suite=TestFindZero` 覆盖标量线性/非线性/平方残差、三维市场、前置批次、n 子集、正负 skip、缩放、独立多组、宏展开、method 0/1、Euler/RK4、短末步、多 Run 隔离、非收敛、奇异 Jacobian、非法参数/布局、NA、取消、非根部、Stock、显式元素、组内配置、多 owner、嵌套/随机诊断及 MDL 导入。

数值参考均为解析根，不宣称存在官方逐次输出或 PySD 实现。普通 `test-state-functions --suite=TestSimultaneous` 全量通过，验证 SCC 调度泛化没有改变既有 SIMULTANEOUS 行为。

最终 Release 与 Debug 均构建 `all-test-targets`，CTest 各 29/29 通过；`git diff --check` 通过。临时基线 worktree 和构建目录已清理，标准 Release/Debug 构建目录保留。

# 随机函数与统计验证

## 可重复工具

在源码根目录执行：

```bash
<RELEASE_BUILD_DIR>/tests/profile/random-samples.exe 20000 > random-samples.csv
python tests/profile/check_random_samples.py random-samples.csv
<RELEASE_BUILD_DIR>/tests/profile/profile-simulation.exe 1000
```

- `tests/profile/RandomSamples.cpp` 使用真实 Document/Plan/Runner 输出五种函数的 20000 个样本及 16 个原始 MT uint32。
- `tests/profile/check_random_samples.py` 使用 NumPy `RandomState` 对照原始 MT，以 SciPy CDF/KS 验证连续分布，并以离散 CDF 左右极限和卡方检验验证 Poisson。
- `scipy.stats.kstest` 的连续型公式不直接用于 Poisson；不将其离散误用结果作为失败依据。
- Python 依赖：NumPy、SciPy。Qt Test 不依赖 Python，C++ 测试另有独立 CDF/KS 实现。

## 独立校验结果

20000 样本、默认 NOISE SEED=4487556：

```text
raw_mt19937: 16 identical
uniform: scipy_D=0.00493082182184 grouped_D=0.00493082182184 p=0.713734
normal_output: scipy_D=0.00478479881286 grouped_D=0.00478479881286 p=0.747727
lognormal_output: scipy_D=0.00410383620086 grouped_D=0.00410383620086 p=0.887738
poisson_output: grouped_D=0.00341324452377 chi_square_p=0.35731
exponential_output: scipy_D=0.00401320660886 grouped_D=0.00401320660886 p=0.902792
```

连续分布的 SciPy 与自研 KS 数值完全一致；Poisson 的 CDF 使用 `scipy.stats.poisson.cdf` 校准，离散统计量采用唯一值分组及 `F(x-)`，卡方检验 p=0.35731。NumPy 的 `MT19937(seed)` 与 `RandomState(seed)` 使用不同种子展开；本项目原始 MT 对照使用后者，与 `std::mt19937` 一致。

## 执行 profile

普通 Release `profile-simulation 1000`：

| 操作 | 数量 | 总耗时 | 归一化耗时 | checksum |
| --- | ---: | ---: | ---: | ---: |
| 随机函数编译 | 1000 | 6.3133 ms | 6.3133 μs/次 | — |
| 五函数组合运行 | 1000 | 1489.1 ms | 1489.1 μs/Run | 18922.6 |
| 五函数实际取样 | 5,000,000 | 1489.1 ms | 0.297819 μs/次 | 每 Run 18.9226 |

同种子重复 Run 的 checksum 完全一致。插桩中，标准分布算法、C++ 数学函数和通用 Evaluator 是主要可见成本，没有异常截断循环或逐 Run 之外的随机流重建热点。`RandomStreamState::stream` 的调用归属存在模板/内联噪声，不据此推断每次取样都创建新流。绝对耗时以普通 Release 为准。

验证同时覆盖固定种子、不同种子、独立/共享 Stream ID、数组逐元素、宏实际调用、Euler/RK4、非法参数、动态 NOISE SEED 和不支持 NOISE RNG。Release、Debug 全量 CTest 均为 18/18，包含完整 XMILE corpus。

## 完整 RANDOM 连续组

新增 RANDOM 0 1、UNIFORM、EXPONENTIAL、GAMMA、WEIBULL。`test-simulation --suite=TestSimulation extendedRandomContinuous` 覆盖均值/方差、CDF/KS、固定种子、r=0、截断后 NA、非法参数和数组/RK4；`test-io --suite=TestMdlFile extendedRandomFunctions` 验证多词 MDL 映射。

20000 样本经 `random-samples` 与 `check_random_samples.py` 独立校验，新增连续组的 SciPy D 为：Exponential 0.004393、Gamma(order=2) 0.005741、归一化 Weibull(shape=2) 0.004668，均通过 p>0.01 门禁；原五函数和原始 MT 对照保持通过。

性能采用 `profile-builtins`、扩展后的 `profile-simulation` 和同目录 stash A/B。候选轮次曾出现整体 4–5 倍变慢，但 stash 后不含 RANDOM 的 HEAD 在相同构建目录也同样缓慢，checksum 完全一致，因此不归因于代码。旧函数 mapped 参数容量保持 4，新 RANDOM 才使用容量 7。

## RANDOM 正态与离散组

新增 RANDOM NORMAL、BINOMIAL、NEGATIVE BINOMIAL、POISSON。`test-simulation --suite=TestSimulation extendedRandomDiscrete` 验证均值/方差、整数性、stretch/shift、常量、非法参数、NA 和数组/RK4；MDL 多词映射由同一 `extendedRandomFunctions` 用例覆盖。

20000 样本的 SciPy grouped KS 均为：Random Normal 0.004936、Binomial 0.005089、Negative Binomial 0.005006、Poisson 0.002982，全部通过 0.02 门禁。Negative Binomial 明确验证标准失败次数加 N 的官方输出语义。

`profile-simulation` 新增 extended_discrete 组合，记录实际取样数和 checksum；原五函数及 random_checksum_per_run=18.9226 不变。环境耗时沿用 stash A/B 审查，不把整体负载变化归因于新增函数。

## RANDOM BETA 与 TRIANGULAR

`extendedRandomBetaTriangular` 验证 Beta 变换均值/方差、Triangular 分段 CDF/KS、常量、截断 NA、非法参数、固定种子和数组/RK4。SciPy 20000 样本 D 分别为 0.006243 和 0.005185，均通过。

`profile-simulation` 的 beta_triangular 组合记录实际取样数与 checksum；环境恢复正常后的同轮既有 random_checksum_per_run 仍为 18.9226，未观察到由本组导致的稳定其它函数回退。

## RANDOM LOOKUP

`test-simulation --suite=TestSimulation randomLookupFunction` 覆盖三角 PDF 的均值/方差、分段反演 CDF/KS、固定种子、r=0、截断 NA、负/零面积 PDF、非 Lookup 参数和数组/RK4；MDL 映射由 `extendedRandomFunctions` 验证。

20000 样本的 SciPy D=0.010462，p=0.0249221，通过既有 0.02/0.01 门禁。`profile-simulation` 的 random_lookup 组合记录每次 Run 1000 次真实取样和 checksum；同轮既有 random_checksum_per_run=18.9226 不变。CDF 只在公式调用点临时构建，不写回 Plan 或 LookupDefinition。

## 既有函数与计算性能复核

`SimulationProfile.cpp` 的直接 STEP/RANDOM 微基准必须保留完整 `BuiltinCallNode`；保存为 `BoundCallNode` 会发生对象切片，使求值读取无效签名。修正前两边随机 checksum 都错误地为 0，所得约 3.4 倍差异无效。修正后两种实现的真实 checksum 均为 5002530.8079725802，计时外的非零/有限 checksum 门禁保留该验证场景。

既有随机分支先于扩展 RANDOM 分派。最终三轮候选与五轮 master 的 Release `profile-simulation 1000` 中位数为：

| 场景 | master | 候选 | 变化 |
| --- | ---: | ---: | ---: |
| 直接 RANDOM | 43.4554 ns/次 | 42.2549 ns/次 | -2.76% |
| 五函数组合 | 827.883 μs/Run | 825.877 μs/Run | -0.24% |
| Euler | 318.876 ms/1000 Run | 296.918 ms/1000 Run | -6.89% |
| RK4 | 839.339 ms/1000 Run | 815.547 ms/1000 Run | -2.83% |
| 数组 Euler | 2389.17 ms/1000 Run | 2333.14 ms/1000 Run | -2.35% |
| 时间输入函数 | 597.661 ms/1000 Run | 596.814 ms/1000 Run | -0.14% |
| 宏求值 | 289.462 ms/1000 Run | 280.847 ms/1000 Run | -2.98% |

五函数 breakdown 另一入口为 master 832.6426、候选 841.8146 μs/Run（+1.10%），framework_5 为 347.9488、358.9196 μs/Run（+3.15%），轮次范围与 master 重叠，未形成稳定回退。所有既有 checksum 不变。完整定位、异常轮次和回归环境记录见 `docs/history/2026-12-04-random-mapped-regression-done.md`。

# 数组逻辑布局与历史 Canonical Profile

> 当前设计已彻底移除 Canonical。本文前半部分记录当时的优化和回退证据，仅用于解释移除决定；现行逻辑行主序结果见文末。不要将其中的 Canonical 实现说明当作当前设计。

## 目标与测量边界

本优化只统一仿真内部 values 的物理顺序，不改变 dimensions/shape 的声明顺序、下标、Run 输出、归约、RANK 或随机取样顺序。公开 ArrayValue 和通用 Logical 求值保持原行为；Canonical 输入在夹具中显式转换为规范物理布局，避免只用总和掩盖错误配对。

使用现有 `profile-array`，新增 `left[M,N] + right[N,M]`。两个数组逻辑值相同，输出逐元素必须等于 `2 * left`，同时核对 checksum、分配数和字节数。

```bash
cmake --build <RELEASE_BUILD_DIR> --target profile-array --parallel
<RELEASE_BUILD_DIR>/tests/profile/profile-array.exe 100000 16
<RELEASE_BUILD_DIR>/tests/profile/profile-array.exe 100000 4
```

`array_binary_reordered` 保留 Logical 对照，`array_binary_reordered_canonical` 测量规范物理布局。16/4 分别表示 N=16/4，M 固定为 3。

## 生产代码基线

| 场景 | 总耗时 ms | ns/次 | checksum | 分配数 | 请求字节 |
| --- | ---: | ---: | ---: | ---: | ---: |
| N=16，Logical 异序 | 485.8813 | 4858.813 | 2352 | 200000 | 8000000 |
| N=4，Logical 异序 | 185.7730 | 1857.730 | 156 | 200000 | 8000000 |

基线每次迭代分配一个重排输入结果和一个最终输出；同布局二元运算只分配一个输出。热点是重复建立维度映射、坐标和完整重排 ArrayData，而不是算术本身。

## 最终三轮

| N | 场景 | 三轮总耗时 ms | 三轮 ns/次 | checksum | 每次迭代分配 |
| ---: | --- | --- | --- | ---: | ---: |
| 16 | Logical 对照 | 424.2221 / 426.5557 / 422.3953 | 4242.221 / 4265.557 / 4223.953 | 2352 | 2 |
| 16 | Canonical | 76.0638 / 76.1017 / 74.6705 | 760.638 / 761.017 / 746.705 | 2352 | 1 |
| 4 | Logical 对照 | 179.8889 / 180.8499 / 179.9415 | 1798.889 / 1808.499 / 1799.415 | 156 | 2 |
| 4 | Canonical | 70.2599 / 64.8844 / 64.5580 | 702.599 / 648.844 / 645.580 | 156 | 1 |

按三轮均值：原始基线到 Canonical 的归一化耗时分别下降约 84.4%（16）和 64.2%（4）；同一最终可执行文件内 Logical→Canonical 分别下降约 82.2% 和 63.1%。每次迭代少一次 ArrayData 分配和约 4 MB/100000 次的 values 请求字节。所有轮次都执行完整逐元素输出校验，不只比较总和。

## 对原有执行路径的影响

`profile-simulation 1000` 在 INITIAL 合并后的基线与最终两轮：

| 场景 | 基线 | 最终轮次 1 | 最终轮次 2 | 单位 | checksum |
| --- | ---: | ---: | ---: | --- | --- |
| Euler | 381.309 | 388.392 | 367.167 | ms | 2.09592e+07 |
| RK4 | 1328.910 | 1326.190 | 1289.690 | ms | 2.20265e+07 |
| 数组 Euler | 7897.370 | 6669.490 | 6523.180 | ms | 2.87121e+67 |
| 时间输入 | 732.357 | 783.447 | 774.122 | ms | 6000 |
| 随机函数 | 1550.840 | 1704.080 | 1674.960 | ms | 18922.6 |

`profile-delay 100 1000 16`：

| 场景 | 基线 ns/element-step | 最终轮次 1 | 最终轮次 2 | 运行期分配 |
| --- | ---: | ---: | ---: | --- |
| material_n_array | 300.053 | 298.373 | 291.917 | 201800 / 8084000 B，均不变 |
| information_n_array | 246.077 | 246.645 | 243.886 | 同上 |

审查过程中曾出现两类新成本并已消除：通用 Logical 坐标工具造成的回退，以及恒等布局 Run 查询和随机逐元素映射引入的额外分配。最终一维/已排序数组直接复用原句柄，随机映射只在非恒等布局时按函数调用建立一次。Delay 的 checksum、运行期分配数和字节数与基线一致。

普通仿真不同轮次存在环境波动，不把单个百分比解释为所有模型的普遍收益。主要结论限定在可重复的异序二元负载：消除重复重排和一次分配，且逻辑语义不变。

## 时间输入与随机函数热点复查

在提交 `b4d17a1` 后，使用 master `12fd6d2` 与当前版本分别构建同一 Release `profile-simulation 1000`，正反向交替四轮。前三个正常轮次如下；第四轮当前进程受到明显系统干扰，单独保留，不纳入正常轮均值。

| 场景 | master 前三轮 ms | 当前前三轮 ms | 前三轮均值变化 |
| --- | --- | --- | ---: |
| 时间输入 | 723.042 / 726.225 / 732.572 | 777.231 / 767.539 / 780.222 | +6.56% |
| 随机函数 | 1556.000 / 1562.990 / 1542.590 | 1683.980 / 1674.580 / 1688.800 | +8.28% |

第四轮 master 时间/随机为 734.371/1550.290 ms，当前为 3916.430/8532.910 ms，属于异常离群值；保留原始记录，不用它支持或否定实现。所有轮次时间 checksum 均为 6000，随机每 Run checksum 均为 18.9226。

随后以独立 `-O3 -g -pg` 构建运行同一负载，并使用对应版本的可执行文件读取 gmon 数据。插桩总耗时：

| 场景 | master ms | 当前 ms | 变化 |
| --- | ---: | ---: | ---: |
| 时间输入 | 1467.27 | 1523.11 | +3.81% |
| 随机函数 | 2380.89 | 2538.76 | +6.63% |

主要 self-time 与调用计数对比：

| 热点 | master | 当前 | 解释 |
| --- | ---: | ---: | --- |
| mappedFunction，时间输入相关 #4/#5/#6 | 各 0.01 s | 各 0.01 s | 未发现新增自身耗时 |
| RandomStreamState::stream，5010000 次 | 0.01 s | 0.01 s | 调用次数与自身耗时相同 |
| normal_distribution，2004000 次 | 0.03 s | 0.00 s | 采样归属波动，不解释回退 |
| poisson_distribution，1002000 次 | 0.00 s | 0.01 s | 采样分辨率 0.01 s |
| Evaluator::builtin | 0.05 s | 0.06 s | 小差异，不能解释全部回退 |
| Runner 公共求值 lambda | 0.09 s | 0.19 s | 包含其它场景，不能当作时间/随机独立热点 |
| ArrayStorage::storageStrides | 不存在 | 0.02 s，16032002 次 | 来自数组场景，不经过标量时间/随机路径 |

源码与热点共同确认：时间输入和随机函数的标量参数分支在维度数组逻辑之前直接返回，ArrayStorage 不执行。当前没有找到新增的标量算法、容器分配或随机取样工作，不能据此宣称回退只是环境噪声；编译器内联/代码布局影响是一个待验证解释，而非已证实根因。后续若继续优化，应先隔离标量 mappedFunction 的指令与内联差异，不应通过改变时间或随机语义补偿耗时。

## 全部执行步骤对比

以下仍为上述 master/当前交替四轮中的正常前三轮均值，单位为 μs/操作；操作次数在四个轮次中完全一致。编译类操作与执行类操作分开解读。

| 独立计时步骤 | master | 当前 | 变化 |
| --- | ---: | ---: | ---: |
| settings_validate | 0.009183 | 0.010017 | +9.07% |
| settings_qds_roundtrip | 778.054 | 780.017 | +0.25% |
| settings_xmile_roundtrip | 738.750 | 742.663 | +0.53% |
| simulation_document_copy_xml | 24.214 | 24.427 | +0.88% |
| simulation_compile | 3.972 | 3.966 | -0.16% |
| simulation_lookup_compile | 3.022 | 3.879 | +28.38% |
| simulation_macro_compile | 5.542 | 4.475 | -19.25% |
| simulation_random_compile | 7.091 | 7.563 | +6.65% |
| simulation_euler | 388.468 | 371.649 | -4.33% |
| simulation_rk4 | 1326.073 | 1294.517 | -2.38% |
| simulation_array_euler | 7895.200 | 6566.260 | -16.83% |
| simulation_lookup_solver | 123.213 | 118.541 | -3.79% |
| simulation_time_input_functions | 727.280 | 774.997 | +6.56% |
| simulation_macro_solver | 169.933 | 167.255 | -1.58% |
| simulation_random_functions | 1553.860 | 1682.453 | +8.28% |
| simulation_result_lookup | 0.0565 | 0.0573 | +1.36% |

`euler_step`、`rk4_step/rk4_evaluation`、`array_element_step`、`lookup_evaluation`、`time_input_evaluations`、`macro_evaluations` 和 `random_evaluations` 只是上述同一耗时的归一化视图，不作为额外独立阶段重复累计。

主要结论：

- 普通 Euler、RK4、数组 Euler、Lookup 和宏求值分别改善 4.33%、2.38%、16.83%、3.79% 和 1.58%，不是只有目标微基准受益。
- QDS/XMILE、Document XML 副本和普通编译差异在约 1% 内；Lookup 编译 +28.38% 的绝对差约 0.86 μs/次，不能外推为求解回退，Lookup 求解反而改善 3.79%。
- settings_validate 和结果查询的百分比对应极小绝对耗时，不作为合并决策依据。
- 时间输入与随机函数仍是唯一成组、连续出现的执行回退，不能由其它场景改善来掩盖。
- 全部轮次的操作次数和 checksum 均无差异。该结果支持保留 Canonical 结构，但仍不宣称所有执行步骤都受益。

## 随机执行场景分步对比

为定位随机运行期回退，在现有 `profile-simulation` 内直接增加分解场景，保持原可执行文件、链接和调用路径一致。分别测量常量执行框架、五个单项随机分布、五项组合及仅初始化，master 与当前各三轮，单位 ms/1000 Run。

| 场景 | master 均值 | 当前均值 | 变化 |
| --- | ---: | ---: | ---: |
| framework_1 | 111.284 | 107.116 | -3.75% |
| framework_5 | 252.232 | 252.279 | +0.02% |
| RANDOM | 298.610 | 318.304 | +6.60% |
| NORMAL | 357.983 | 371.430 | +3.76% |
| LOGNORMAL | 447.193 | 465.199 | +4.03% |
| POISSON | 386.986 | 399.570 | +3.25% |
| EXPRND | 373.536 | 392.714 | +5.13% |
| 五项组合 | 1532.791 | 1637.484 | +6.83% |
| 仅初始化 | 18.827 | 18.456 | -1.97% |

所有场景的 checksum 一致。常量框架没有回退，仅初始化还略快，因此差异不在编译、初始化、结果保存或每变量公共执行框架，而在各随机分布的运行期标量求值。最简单的 RANDOM 已出现约 6.6% 回退，说明不能只归因于对数、正态或 Poisson 分布算法；共同 mappedFunction 标量路径及其生成代码是下一步审查边界。

曾用独立 `RandomExecutionProfile` 工具获得组合场景约 3 倍耗时的异常结果。把同一场景并入原 `profile-simulation` 后，组合耗时与原 `random_functions` 一致，证明独立工具存在测量/链接布局异常，其数值不用于生产归因；原始文件保留，但不作为结论。有效分解工具保留在 `tests/profile/SimulationProfile.cpp`，输出 `breakdown_scenario` 行。

## RANDOM 内部步骤与相关容器操作

在原 profile 中进一步直接测量 RandomStreamState、均匀分布、ExecutionStack 和直接公式求值，三轮均值如下（ns/次）：

| 操作 | master | 当前 | 变化 |
| --- | ---: | ---: | ---: |
| Stream 查找 | 2.571 | 2.345 | -8.79% |
| 均匀分布生成 | 5.118 | 4.902 | -4.22% |
| Stream + 分布生成 | 6.572 | 6.497 | -1.15% |
| 空 ExecutionStack 恢复 | 3.022 | 2.926 | -3.19% |
| 两个参数的入栈/恢复 | 13.471 | 14.109 | +4.74% |
| Number 求值 | 3.753 | 3.772 | +0.50% |
| STEP 求值 | 92.992 | 101.197 | +8.82% |
| RANDOM 求值 | 186.829 | 197.507 | +5.72% |

这些结果把 RANDOM 回退定位到 mappedFunction 的标量参数栈与求值封装路径，而不是 RandomStreamState 或均匀分布生成。两个参数的栈操作本身也有约 4.7% 回退，STEP 同样出现约 8.8% 回退，证明它不是 RANDOM 独有问题。当前证据不支持修改随机分布实现；需要审查的是 mappedFunction 参数入栈/恢复和标量结果封装的生成代码。

## 相关代码原因审查与修改建议

`mappedFunction` 在标量参数路径中使用 ExecutionStackGuard，并把两个参数 pushValue 后恢复；RANDOM 还经过 streamId、RandomStreamState、分布生成和 mappedResult。数组布局修改扩大了该模板的数组分支，加入 ordered 循环及 ArrayStorage 调用。Release 反汇编显示，master 的 mappedFunction 标量返回路径直接内联 Guard 恢复，当前版本则调用独立 ExecutionStackGuard 析构，再进入 restore/QVector resize。两版函数栈帧和寄存器保存也不同，说明模板扩大已改变编译器内联与代码布局。

这解释了为什么 STEP 与 RANDOM 都回退，而 Number、Stream 查找和分布生成没有回退。强制 always_inline 只能处理其中一层，不能消除 pushValue/restore 的真实成本；直接 restore 微基准也说明 variant/QVector 代码布局同样受影响。

建议按以下顺序处理：

1. 首选结构拆分：mappedFunction 的标量路径用固定大小 `std::array<Value, maximumTimeFunctionArguments>` 保存已求值参数，全标量时直接 operation + mappedResult，不创建 ExecutionStackGuard，不做 QVector 入栈/恢复。
2. 首个数组参数出现时转入独立 mappedArrayFunction，由该函数持有 ExecutionStackGuard，并复用已经求值的前缀和当前值，保证所有参数只求值一次、随机顺序和错误位置不变。现有 Canonical 数组逻辑整体迁移，不在标量路径保留其代码。
3. 不建议添加 always_inline、调整全局优化参数、给 RANDOM 写特判、删除 RAII 或改变随机实现。仅把数组代码移到 helper 是较小的备选，但它仍保留标量栈工作，只能验证内联是否恢复，不能作为 guaranteed fix。
4. 验证直接 micro：stack_restore_two、evaluation_step、evaluation_random、uniform_generation；再跑完整 profile-simulation、异序 Canonical 和全部参考测试。验收不仅看总耗时，还要确认参数没有重复求值、随机序列一致、数组分配没有意外增加、Release 后 Debug 全量通过。

当前仅完成分析和建议，未修改生产实现。

## Canonical 移除后的逻辑行主序结果

基线为 `e3ff892`，候选为移除 Canonical 后的实现。两版使用相同 GCC 8.1.0、Qt 5.15.18 静态 Release 和默认 `-O3 -DNDEBUG`；保留基线可执行文件，与候选在当前环境交替运行。所有场景 checksum 一致。

### 异序微基准

`profile-array 100000 16`：

| 实现 | 总耗时 ms | ns/次 | 分配 | checksum |
| --- | ---: | ---: | ---: | --- |
| 基线 Logical | 437.651 | 4376.507 | 200000 | 2352 |
| 当前 Logical | 440.926 | 4409.258 | 200000 | 2352 |
| 基线 Canonical 对照 | 80.120 | 801.198 | 100000 | 2352 |

移除没有给既有 Logical 路径增加明显分配或重复重排；当前与基线 Logical 差异约 +0.75%。Canonical 在这一人工异序场景中仍然快很多，但该收益只适用于目标微基准，不再作为保留全局物理语义的依据。

### 普通仿真、Delay 与状态宏

| 场景 | 基线 | 当前 | 变化 | 单位 |
| --- | ---: | ---: | ---: | --- |
| 普通 Euler | 178.837 | 189.522 | +5.98% | ms/1000 Run |
| 普通 RK4 | 536.391 | 550.156 | +2.57% | 同上 |
| 数组 Euler | 5379.930 | 5183.200 | -3.66% | 同上 |
| 时间输入 | 353.413 | 364.779 | +3.21% | 同上 |
| 宏求解 | 239.116 | 246.620 | +3.13% | 同上 |
| 随机函数 | 660.484 | 672.375 | +1.80% | 同上 |
| Delay material array | 525.178 | 507.112 | -3.44% | ms/100 Run |
| Delay information array | 429.218 | 413.843 | -3.58% | 同上 |
| 状态宏 Euler array | 3036.395 | 2921.673 | -3.78% | ms/50 Run |
| 状态宏 RK4 array | 12041.390 | 11731.078 | -2.58% | 同上 |

Delay 和状态宏分配数/字节不变。普通标量场景的小幅回退保留为事实，不归因于已证实的指令根因；数组、Delay、随机、时间和状态结果的数值均不变。

结论：移除 Canonical 消除了全局物理布局对表达式、宏参数、随机/归约和 Run 的职责侵入。异序 Stock/Flow 改为编译期局部映射，保留合法模型和守恒语义。当前取舍接受人工异序微基准的明确性能损失，不以该负载驱动正确性设计。

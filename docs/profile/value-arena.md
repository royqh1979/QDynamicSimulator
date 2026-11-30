# ValueArena 对照实验

## 目的与方法

验证全局阶段值和宏局部绑定采用统一 ValueArena/ExecutionStack 后，对无局部变量宏及普通函数的影响。ValueArena 拥有全局和内部变量 Value 及 valueSP；ExecutionStack 保存直接 Value 或 ValueSlot 条目及 entrySP，调用帧使用 frameCount。压入输出 slot 不修改目标值，实际读写才访问 Arena。

基线为 `5ec5ddf` 的固定 StateSlot + QVector 实现。候选使用原始连续存储和固定数量上限；局部容量使用集中命名的默认常量，未来可接入配置。全局区按 Plan 变量数一次分配，阶段复制不涉及宏帧。

```bash
<BASELINE_DIR>/profile-simulation.exe 1000
<CANDIDATE_BUILD_DIR>/tests/profile/profile-simulation.exe 1000
<BASELINE_DIR>/profile-output-parameters.exe 1000 1000
<CANDIDATE_BUILD_DIR>/tests/profile/profile-output-parameters.exe 1000 1000
```

两边均为 Windows 11、GCC 8.1.0、Qt 5.15.18 静态 Release，执行三轮交替测量。完整原始轮次、首轮回退与修正见 [实验记录](../history/2026-11-30-value-arena-experiment-done.md)。

## 最终结果

| 场景 | 基线均值 | ValueArena 均值 | 变化 |
| --- | ---: | ---: | ---: |
| 无输出宏 Euler | 276.964 ns/步 | 272.778 ns/步 | -1.5% |
| 带输出宏 Euler | 307.032 ns/步 | 304.884 ns/步 | -0.7% |
| DELAYP Euler | 479.875 ns/步 | 475.632 ns/步 | -0.9% |
| 宏求解 | 215.436 ms | 214.599 ms | -0.4% |
| 时间输入 | 465.986 ms | 469.922 ms | +0.8% |
| Lookup | 155.502 ms | 161.703 ms | +4.0% |
| Stock Euler | 248.762 ms | 220.902 ms | -11.2% |
| Stock RK4 | 774.860 ms | 624.193 ms | -19.4% |
| 数组 Euler | 5913.007 ms | 5876.537 ms | -0.6% |

无输出宏没有明显回退，主宏接近基线；Lookup 的约 4% 回退保留，不声称普通函数完全无影响。首轮 Lookup/时间函数回退还包含纯代数 DT 的新增全局复制，修正为仅 Stock/显式 INTEG 需要新全局状态时复制区域。

候选只用于设计审核，未自动提交或合并。核心仿真、求值和 I/O 参考测试通过；完整 Release/Debug 回归结果记录在实验 history 中。

后续分层、零步和容量归零对照确认：两版 Lookup 均保持内联，LookupDefinition 本身约 3.1 ns/次；回退来自无局部变量时每次 Run 仍分配约 2.4 MB 局部区。最终改为 Plan 在编译期决定局部容量，无内部局部变量时为 0，保留统一 ValueSlot 且无需搬迁。

最终结果：

| 场景 | 基线 | 修正后 | 变化 |
| --- | ---: | ---: | ---: |
| Lookup | 158.725 ns/步 | 151.287 ns/步 | -4.7% |
| TIME | 145.953 ns/步 | 138.688 ns/步 | -5.0% |
| StateRead | 204.099 ns/步 | 194.801 ns/步 | -4.6% |
| 无输出宏 Euler | 275.280 ns/步 | 261.706 ns/步 | -4.9% |
| 带输出宏 Euler | 305.580 ns/步 | 289.943 ns/步 | -5.1% |
| DELAYP Euler | 477.320 ns/步 | 463.088 ns/步 | -3.0% |
| 无输出宏 RK4 | 897.891 ns/步 | 755.444 ns/步 | -15.9% |

详见 [Lookup 回退分析](../history/2026-11-30-value-arena-lookup-profile-done.md)。

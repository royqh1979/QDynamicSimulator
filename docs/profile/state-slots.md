# 仿真固定状态 Slot 性能

## 结构与测量

模型变量在 SimulationPlan 编译期分配 StateSlot。公式引用、Stock/Flow、显式积分、当前/下一/RK4 阶段值、净速率、Run 历史序列和变量元数据使用同一下标，但按各自生命周期分属不同容器。EntityId→StateSlot 的 QHash 只用于编译绑定和外部身份边界。

Release 依赖私有 Plan 的拓扑顺序、失败即停止和完整阶段复制保证先写后读；Debug 用 initialized + Q_ASSERT 检查内部不变量。宏局部变量继续通过 ExecutionStack 的 frame base + slot 直接访问。

复现命令：

```bash
cmake --build <RELEASE_BUILD_DIR> --target profile-simulation profile-output-parameters --parallel
<RELEASE_BUILD_DIR>/tests/profile/profile-simulation.exe 1000
<RELEASE_BUILD_DIR>/tests/profile/profile-output-parameters.exe 1000 1000
```

环境为 Windows 11、GCC 8.1.0、Qt 5.15.18 静态 Release。基线和最终结果均为三轮，checksum 全部不变。完整原始轮次、首轮回退和修正过程见 [重构记录](../history/2026-11-30-simulation-state-slots-done.md)。

## 热点证据

独立 `-O3 -g -pg` 基线中，`QHash<EntityId,Value>::operator[]` 调用 151,242,008 次，self-time 0.60 s（4.21%）；另有 `value()` 21,003,000 次及大量节点析构/复制。`-pg` 总耗时不与普通 Release 比较。

## 最终对比

以下均为三轮均值；总耗时同时保留归一化口径。

| 场景 | 基线总耗时 | 固定 slot 总耗时 | 基线归一化 | 固定 slot 归一化 | 变化 |
| --- | ---: | ---: | ---: | ---: | ---: |
| Euler | 432.358 ms | 255.791 ms | 432.358 ns/步 | 255.791 ns/步 | -40.8% |
| RK4 | 1676.573 ms | 794.133 ms | 1.676573 µs/步 | 0.794133 µs/步 | -52.6% |
| 数组 Euler | 6361.343 ms | 6075.997 ms | 397.584 ns/元素步 | 379.750 ns/元素步 | -4.5% |
| Lookup | 160.328 ms | 156.866 ms | 160.328 ns/求值 | 156.866 ns/求值 | -2.2% |
| 时间输入 | 485.093 ms | 484.689 ms | 485.093 ns/步 | 484.689 ns/步 | -0.1% |
| 宏 | 218.879 ms | 224.011 ms | 218.879 ns/求值 | 224.011 ns/求值 | +2.3% |

输出参数工具的 Euler 结果：

| 场景 | 基线 | 固定 slot | 变化 |
| --- | ---: | ---: | ---: |
| 无输出宏 | 283.477 ns/步 | 280.499 ns/步 | -1.0% |
| 带输出宏 | 326.747 ns/步 | 316.263 ns/步 | -3.2% |
| DELAYP | 514.822 ns/步 | 496.556 ns/步 | -3.5% |

无输出宏/带输出宏每轮分配次数由基线 11000/14000 降为 7000/10000。主宏场景约 2.3% 的均值回退如实保留，不用其它场景收益抵消或隐藏。

首轮实现曾对无 Stock 模型逐步分配空净速率表，导致纯代数场景回退；修正为空 bindings 直接返回。Delay rates 已按实际状态分配，其它零 slot 辅助表不产生实际分配。`reserve()` 只预留容量，直接按 slot 写入的表仍需在功能实际存在时 `resize()`。

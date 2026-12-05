# 标量 Literal 输入与 Plan 复用 Profile

## 场景与不变量

使用 Windows、MinGW GCC 8.1.0、Qt 5.15.18 静态 Release，直接运行：

```bash
cmake --build <RELEASE_BUILD_DIR> --target profile-simulation profile-editor --parallel
<RELEASE_BUILD_DIR>/tests/profile/profile-simulation.exe 1000
<RELEASE_BUILD_DIR>/tests/profile/profile-editor.exe 1000
```

核心模型包含 `start_value=2`、`rate=3/4` 两个无维度普通标量 Literal，Stock 初值引用 `start_value`，Flow 引用 `rate`，Euler 运行 2 步。完整路径每轮执行 XML 副本、完整编译和 Run，共 1000 轮；复用路径只编译一次，每轮建立新值表和独立 Run。两路径必须得到相同 checksum=9000，并分别输出实际完整编译次数。

编辑器 profile 在真实 MainWindow 的 Lock 状态执行 1000 次 Slider 数值更新和 1000 次 Lock/Unlock 切换。Slider 更新必须保持 compilationRevision 不变，最终公式值正确；Lock 切换不得创建模型命令或改变既有 Run。

## 基线与首轮结果

| 操作 | 基线总耗时 | 首轮实现总耗时 | 归一化结果 |
| --- | ---: | ---: | ---: |
| simulation_literal_full_cycle，1000 次 | 281.141 ms | 271.385 ms | 281.141 / 271.385 μs/次；编译 1000 次 |
| simulation_literal_reused_cycle，1000 次 | — | 10.3388 ms | 10.3388 μs/次；编译 1 次 |

复用路径相对基线减少约 96.3% 的总耗时，相对同轮完整路径减少约 96.2%。完整路径自身约 3.5% 的差异只作为环境波动，不作为优化结论。两路径 checksum 均为 9000。

该轮多个未修改场景同步出现约数倍耗时增长，说明存在明显系统负载；这些轮次不用于判断其它函数或积分路径的收益/回退。复用收益有直接编译调用次数（1000→1）和分阶段测量支持，不只依据墙钟时间。

## 编辑器结果

两轮完整 `profile-editor 1000` 均通过全部场景和综合校验：

| 操作 | 第一轮总耗时 | 第二轮总耗时 | 两轮归一化 |
| --- | ---: | ---: | ---: |
| scalar_literal_slider_updates，1000 次 | 758.156 ms | 780.700 ms | 758.156 / 780.700 μs/次 |
| editing_lock_toggles，1000 次 | 81.2194 ms | 83.0008 ms | 81.2194 / 83.0008 μs/次 |

两轮 Slider 的 compilationRevision 增量均为 0。范围/步长设置、数值写回和 Lock 切换均保持模型语义；重复切换从 Locked 开始，1000 次后仍为 Locked。其它 UI 场景在该机不同时段有明显整体负载差异，不与历史不同负载数据直接比较。

## 最终核心复测

在相同较低负载环境下连续两轮结果如下：

| 操作 | 第一轮总耗时 | 第二轮总耗时 | 两轮归一化 |
| --- | ---: | ---: | ---: |
| simulation_literal_full_cycle，1000 次 | 44.2946 ms | 44.7486 ms | 44.2946 / 44.7486 μs/次；编译 1000 次 |
| simulation_literal_reused_cycle，1000 次 | 1.9533 ms | 2.0262 ms | 1.9533 / 2.0262 μs/次；编译 1 次 |

同轮复用分别减少约 95.6% 和 95.5% 的总耗时，与较早高负载轮次约 96% 的比例一致。两轮 checksum 均为 9000，完整编译次数均从 1000 降为 1。较早基线、首轮和最终轮次全部保留，不选择性删除高负载数据。

## Constants 表格、画布 Slider 与 Simulation range

同一 `profile-editor 1000` 增加真实 MainWindow 场景：Slider 当前值更新 1000 次、Range 编辑 1000 次、模型面板选择 1000 次及 Stock 诊断 1000 次。全部通过综合校验，编译修订增量均为 0。

| 操作 | 总耗时 | 每次耗时 |
| --- | ---: | ---: |
| scalar_literal_slider_updates | 1547.13 ms | 1547.13 μs |
| scalar_literal_range_edits | 1459.29 ms | 1459.29 μs |
| model_panel_selection | 877.212 ms | 877.212 μs |
| stock_diagnostic_compile | 452.563 ms | 452.563 μs |

这些数值用于发现表格重建、范围通知和画布代理创建异常，不作为积分性能门槛。Range 的 QDS/MDL 往返、非法值、undo/redo、reset 和只读行为由单元与集成测试验证。

## Diagram 通知分类与 Range 职责复核

最终两轮 `profile-editor 1000` 均验证 `scalar_literal_diagram_updates=0` 和编译修订不增加。数值更新、Range 编辑的原始结果如下：

| 操作 | 第一轮 | 第二轮 |
| --- | ---: | ---: |
| scalar_literal_slider_updates | 1584.01 ms | 277.759 ms |
| scalar_literal_range_edits | 1542.11 ms | 259.675 ms |
| scalar_literal_diagram_updates | 0 次 | 0 次 |
| scalar_literal_compilation_revisions | 0 次 | 0 次 |

第一轮系统负载较高，第二轮多个未修改场景同步大幅缩短，不据此计算优化比例。调用次数直接证明纯 Literal/Range 更新没有进入 Scene 的 diagramUpdated 刷新路径。无显式 Range 的变量由公式编辑器确认生成 Range 后才显示 Slider；wfinv 真实鼠标测试同时验证手柄移动和 min/max 不变。

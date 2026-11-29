# 公式节点与函数分派性能

## 范围与方法

本次将内置函数注册项统一为 arity、FunctionId、FunctionStateKind 和 simulationSupported，按 FormulaNodeKind 做结构分派，并在 Compiler 绑定时生成依赖。FunctionCategory、运行期函数字符串分派及 compileSimulation 对 analyzeDocument 的重复调用被移除。

固定 Release 场景：

```bash
profile-builtins 1000000 16
profile-builtins 1000000 4
profile-delay 100 1000 16
profile-simulation 1000
```

基线为提交 `e4f2707` 的最后一轮同场景结果。两轮优化后结果均直接运行 Release 可执行文件，不在调试器中计时。总耗时、归一化耗时和 checksum 同时保留；变化比例按归一化耗时计算。

## 内置函数热点

| 场景 | 基线总 ms | 基线 ns/轮 | 第一轮总 ms / ns | 第二轮总 ms / ns | 第二轮相对基线 |
| --- | ---: | ---: | ---: | ---: | ---: |
| safe_division_scalar，100 万轮 | 1262.0369 | 1262.037 | 289.6857 / 289.686 | 292.9852 / 292.985 | -76.8% |
| safe_division_array，100 万轮 | 3206.6122 | 3206.612 | 2168.9322 / 2168.932 | 2226.8500 / 2226.850 | -30.6% |
| evaluation_random，100 万轮 | 174.9876 | 174.988 | 81.2216 / 81.222 | 80.9324 / 80.932 | -53.8% |

安全除法和随机函数的所有 checksum 保持不变。主要变化是 Evaluator 不再对每个操作重复比较 nameKey；数组仍执行相同的元素遍历、广播和分配。

SAMPLE/PREVIOUS 的微场景没有明显算法变化，保留波动而不继续调优：

| 场景 | 基线 ns/轮 | 第一轮 | 第二轮 | 结论 |
| --- | ---: | ---: | ---: | --- |
| sample_hold_scalar | 39.588 | 40.226 | 39.885 | 同量级 |
| sample_update_scalar | 55.606 | 57.706 | 55.989 | 同量级 |
| sample_hold_array，16 元素 | 600.628 | 630.468 | 638.860 | 约 5–6% 回退，无新增求值/分配 |
| sample_update_array，16 元素 | 1010.239 | 1031.357 | 1042.438 | 约 2–3% 回退，无新增求值/分配 |
| previous_scalar | 7.377 | 7.431 | 6.811 | 计时噪声范围 |

SAMPLE 的 condition/input/initial 读取计数及 PREVIOUS 的零输入读取均不变。数组回退没有对应的新增遍历或分配证据，不为其增加特判。

## 编译与完整运行

| 场景 | 基线 | 第一轮 | 第二轮 | 说明 |
| --- | ---: | ---: | ---: | --- |
| simulation_compile，1000 次，ms | 4.2301 | 2.1704 | 2.1850 | 约 48% 减少 |
| cached_framework_2 编译，1000 次，ms | 3.3475 | 2.3152 | 2.2734 | 约 32% 减少 |
| sample_update 编译，1000 次，ms | 4.6178 | 2.6272 | 2.3541 | 约 49% 减少 |
| previous 编译，1000 次，ms | 4.5030 | 2.4630 | 2.5391 | 约 44% 减少 |
| macro_compile，1000 次，ms | 4.7698 | 2.9406 | 2.8177 | 约 41% 减少 |
| all 随机组合运行，1000 Run，ms | 1652.4627 | 783.6219 | 796.9852 | 约 52% 减少 |
| 时间输入运行，1000 Run，ms | 777.4380 | 446.8610 | 440.2000 | 约 43% 减少 |
| Euler 普通运行，1000 Run，ms | 391.5670 | 376.3570 | 374.5670 | 约 4% 减少 |
| RK4 普通运行，1000 Run，ms | 1356.1500 | 1310.1100 | 1322.6900 | 约 2–3% 减少 |

编译收益来自不再先构建通用 AnalysisReport 再重新绑定，同时保留支持性预检与宏诊断。普通运行和全部参考结果 checksum 不变；Causes 改读 Plan 中同一引用表，不再重复全局分析。

## Delay 与分配审查

`material_n_array` 基线/两轮分别为 300.184、300.184、300.033 ns/element-step；`information_n_array` 为 246.077、254.216、250.684 ns/element-step。两轮分配数均保持每场景 201800 次，checksum 均为 106.23460554358579。Delay 状态推进没有新增分配或重复遍历，耗时保持同量级。

## 结论与边界

稳定收益来自消除重复名称分派和重复 Analysis，而不是引入新的缓存。运行期函数执行不再比较 nameKey；剩余名称比较只用于宏参数、维度解析、诊断或结果查询。FunctionId/StateKind 不进入历史 Run，Document/Plan 所有权不变。

Release 全量测试除系统剪贴板占用导致的 editor-commands 外均通过；Debug 18/18 通过。该环境失败与数值和分派无关，不记为性能问题。

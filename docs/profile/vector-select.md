# VECTOR SELECT 验证与 Profile

## 协议与验证

[VECTOR SELECT](https://www.vensim.com/documentation/fn_vector_select.html) 公开文档定义 0–10 数值动作和 0–3 错误动作。PySD 3.14.2 的 `vector_select` 实现还确认 action 5 实际为 `expression ^ selection`，与文档文字顺序相反；本实现采用该实际行为。

核心测试覆盖全部动作、无选中/多选中错误、缺失值、压缩、扩展、输入 COW 不变性，以及“一个参数的输出维与另一个参数的同名归约维相互独立”。SubscriptNode 的 reduction 标记在 Parser、宏展开、Compiler 和 Optimizer 间保留，不新增 FormulaNodeKind。

端到端测试直接运行 SDXorg `vector_select/test_vector_select.mdl`，逐时刻、逐数组元素对照其 Vensim DSS 9.2.4 `output.tab`；CTest 入口为 `test-io --suite=TestSimulationResults vectorSelectModel`。PySD 生成的 `tests/data/vector-select.py` 保留用于协议审查，不作为数值通过证据。

当前求值先形成完整第二参数值，尚未实现 Vensim 的逐元素惰性求值、未计算元素豁免及按选择值过滤图表原因；这些不改变已覆盖模型的数值结果，但属于后续执行器/结果分析能力。

## Profile

Release 两轮直接运行：

```bash
profile-builtins.exe 100000 16
```

`vector_select_weighted_sum` 对 16 元素输入和选择数组执行一次完整加权归约：

| 两轮总耗时 ms | 两轮每轮 ns | checksum | input_reads/轮 |
| --- | --- | --- | --- |
| 523.2870 / 519.7348 | 5232.870 / 5197.348 | 1496 | 2 / 2 |

每轮只读取一次选择数组和一次表达式数组，没有重复源读取，也不创建完整广播结果。当前每个输出/归约组合需要坐标拆分与组合，QVector 坐标容器是待进一步测量的候选热点；本轮没有采样或分配计数证据将其量化，因此不做优化。

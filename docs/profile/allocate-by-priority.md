# ALLOCATE BY PRIORITY 验证与 Profile

## 参考验证

核心测试覆盖供给为零、充足、部分供给、优先级进入、同优先级比例分配、输入不变性及非法请求/宽度/供给/size。

`test-io --suite=TestSimulationResults allocateByPriorityModel` 直接执行 SDXorg `allocate_by_priority` 模型，逐时刻、逐元素对照 Vensim DSS 输出，覆盖 0D、1D、2D、3D、4D 和不同批维度。

另运行：

```bash
python tests/reference/check_allocate_by_priority.py
```

PySD 3.14.2 实际执行同一模型，与 Vensim 参考的 255 个共享列逐列通过 `rtol=2e-4, atol=2e-6`；最大绝对误差为 4.761904762062841e-05。PySD 输出保存为 `tests/data/allocate-by-priority-pysd.csv`，生成的 `tests/data/allocate-by-priority.py` 保留。

## Profile

Release 两轮直接运行 `profile-builtins.exe 100000 16`；每轮对 16 项请求分配总需求的一半：

| 两轮总耗时 ms | 两轮每轮 ns | checksum | input_reads/轮 |
| --- | --- | --- | --- |
| 231.7461 / 222.7532 | 2317.461 / 2227.532 | 68 | 2 / 2 |

每轮读取一次请求和一次优先级；供给和宽度为标量。事件推进使用显式斜率数组，避免重复除法；批维通过只读坐标视图访问，不生成完整广播副本。两轮 checksum 与总供给一致，无状态或额外输入复制。

# ACTIVE INITIAL 验证与 Profile

## 验证

核心测试覆盖 Stock 初始化、Euler/RK4、数组、宏和非法嵌套。`test-io --suite=TestSimulationResults activeInitialModel` 对照 SDXorg 的 Vensim 输出；`tests/reference/check_active_initial.py` 另运行 PySD 3.14.2，普通模型的 3 个共享列全部通过，并保存 `tests/data/active-initial-pysd.csv` 与生成的 `tests/data/active-initial.py`。

循环模型 `active_initial_circular` 暂不作为 ACTIVE INITIAL 本体通过证据，留待独立依赖协议设计。

## Profile

Release 直接运行两轮：

```bash
profile-builtins.exe 100000 16
```

`active_initial_runtime` 每轮只读取 active eq 一次，不读取 initial eq：

| 两轮总耗时 ms | 两轮每轮 ns | checksum | input_reads/轮 |
| --- | --- | --- | --- |
| 10.2556 / 10.0769 | 102.556 / 100.769 | 136 | 1 / 1 |

实现没有缓存分配、历史状态或初始化扫描。分阶段求值和依赖提交之外，不进行额外工作。

# DEMAND AT PRICE 验证与 Profile

## 协议与验证

[DEMAND AT PRICE](https://www.vensim.com/documentation/fn_demand_at_price.html) 公开文档定义 ptype 0–5：固定、矩形、三角、正态、指数和常弹性。函数只由当前请求、profile 和 price 决定，不需要状态或 FIND MARKET PRICE。

核心测试覆盖六种类型的已知结果、非法类型和负请求。`tests/data/demand-at-price.mdl` 另覆盖六种类型与两个请求组成的批次数组。PySD 3.14.2 没有该函数实现，不伪造 PySD 参考。

```bash
python tests/reference/generate_demand_at_price.py
```

脚本同时生成固定 MDL 和由 NumPy/SciPy 公式计算的 `tests/data/demand-at-price-output.csv`。CTest 入口为 `test-io --suite=TestSimulationResults demandAtPriceModel`。

## Profile

Release 两轮直接运行 `profile-builtins.exe 100000 16`，每轮对 16 个矩形 profile 请求求中心价格处的需求：

| 两轮总耗时 ms | 两轮每轮 ns | checksum | input_reads/轮 |
| --- | --- | --- | --- |
| 113.4849 / 112.3005 | 1134.849 / 1123.005 | 68 | 2 / 2 |

每轮分别读取请求和 profile 一次，直接计算结果，没有求解器、历史、名称查询或完整广播副本。

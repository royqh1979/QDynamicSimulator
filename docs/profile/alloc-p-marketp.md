# ALLOC P / MARKETP 验证与 Profile

## 协议与参考

实现依据公开的 [Vensim Wood 算法资料](https://vensim.com/allocation-by-priority/)：ALLOC P 计算请求矩形在市场优先级右侧的面积，MARKETP 求总面积等于供给的优先级。PySD 3.14.2 没有这两个函数的实现，因此不声称有 PySD 数值参考。

核心测试覆盖全满足、全零、部分分配、市场优先级、非法 width/supply/size，以及 ALLOCATE BY PRIORITY 的等价结果。`tests/data/alloc-p-marketp.mdl` 使用官方示例参数并增加直接分配对照和总分配守恒。

```bash
python tests/reference/generate_alloc_p_marketp.py
```

脚本使用 NumPy 和 SciPy `brentq` 生成 `tests/data/alloc-p-marketp-output.csv`。CTest 入口为 `test-io --suite=TestSimulationResults allocPMarketPModel`。

## Profile

Release 两轮直接运行 `profile-builtins.exe 100000 16`。两个场景使用相同优先级和半供给：

| 场景 | 两轮总耗时 ms | 两轮每轮 ns | checksum | input_reads/轮 |
| --- | --- | --- | --- | --- |
| alloc_p | 97.8209 / 102.5948 | 978.209 / 1025.948 | 68 | 2 / 2 |
| marketp | 514.1995 / 521.8494 | 5141.995 / 5218.494 | 约 1 | 2 / 2 |

每轮分别读取请求和优先级一次。ALLOC P 直接计算截断面积；MARKETP 执行 80 次单调二分，不保存跨 DT 工作区。没有重复名称查询或完整广播副本。

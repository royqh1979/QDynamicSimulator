# VECTOR SORT ORDER / RANK / REORDER 验证与 Profile

## 协议与验证

公开协议规定：SORT ORDER 返回排序后各位置的零基原下标；RANK 返回各原元素从 1 开始的名次；REORDER 按零基顺序数组重排。三者只处理最后一维，前面的维度构成独立批次。稳定排序为重复值保留原索引顺序，符合官方“相同值获得连续名次”的约束。

核心测试覆盖升降序、重复值、两批二维数组、RANK 逆置换、REORDER、输入 COW 不变性，以及非标量、非有限方向、非整数和越界顺序等错误。

`tests/data/vector-order.mdl` 使用固定字面量输入，不依赖外部 XLSX。PySD 3.14.2 实际运行生成全部参考列：

```bash
python tests/reference/generate_vector_order.py
```

输出为 `tests/data/vector-order-output.csv`，生成的 `tests/data/vector-order.py` 保留。CTest 入口为 `test-io --suite=TestSimulationResults vectorOrderModel`。SDXorg 原始 `vector_order` 模型的 GET DIRECT DATA 和维度映射没有在本轮冒充支持。

## Profile

Release 两轮直接运行 `profile-builtins.exe 100000 16`：

| 场景 | 两轮总耗时 ms | 两轮每轮 ns | checksum | input_reads/轮 |
| --- | --- | --- | --- | --- |
| vector_sort_order | 43.1877 / 44.2156 | 431.877 / 442.156 | 120 | 1 / 1 |
| vector_rank | 42.7904 / 42.0408 | 427.904 / 420.408 | 136 | 1 / 1 |
| vector_reorder | 36.3028 / 35.8638 | 363.028 / 358.638 | 136 | 2 / 2 |

SORT ORDER 和 RANK 每轮只读取一次输入；REORDER 分别读取一次输入和顺序数组。每批只创建一个索引容器，不复制完整输入后再排序；RANK 直接写逆置换，不再执行第二次排序。当前无需进一步优化。

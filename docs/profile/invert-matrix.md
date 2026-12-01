# INVERT MATRIX 验证与 Profile

## 算法与验证

INVERT MATRIX 对最后两个 n×n 维度执行带部分主元选择的 Gauss–Jordan 求逆，前面的维度作为独立批次。输入只读，奇异和非有限矩阵明确失败；显式 n 必须是与末两维一致的正整数。

核心测试覆盖已知 2×2 逆矩阵、尺寸不符、非标量输入、奇异矩阵、NaN 和输入 COW 不变性。`tests/data/invert-matrix.mdl` 另含 2×2、两个批量 2×2 和一个 3×3 矩阵。

参考生成命令：

```bash
python tests/reference/generate_invert_matrix.py
```

PySD 3.14.2 实际运行模型，生成脚本同时使用 NumPy `linalg.inv` 独立验证每组逆矩阵，再保存 `tests/data/invert-matrix-output.csv`。生成的 `tests/data/invert-matrix.py` 保留，CTest 入口为 `test-simulation-results invertMatrixModel`。

## Profile

Release 两轮直接运行 `profile-builtins.exe 100000 16`。`invert_matrix` 每轮求一个 16×16 单位矩阵的逆，覆盖完整主元、归一化和消元循环：

| 两轮总耗时 ms | 两轮每轮 ns | checksum | input_reads/轮 |
| --- | --- | --- | --- |
| 1627.9693 / 1575.4417 | 16279.693 / 15754.417 | 16 | 1 / 1 |

每轮只读取一次输入，每批创建一个工作矩阵和一个逆矩阵，算法复杂度为每批 O(n^3)。没有运行期名称查询、历史状态或重复输入复制；当前不进一步优化。

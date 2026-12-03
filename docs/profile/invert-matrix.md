# INVERT MATRIX 验证与 Profile

## 算法与验证

INVERT MATRIX 对最后两个 n×n 维度执行 Eigen `FullPivLU` 可逆性判断和求逆，前面的维度作为独立批次。输入按逻辑行主序直接映射为 Eigen 行主序矩阵，输出保持原扁平顺序。输入只读，奇异、非有限输入及非有限求逆结果明确失败；显式 n 必须是与末两维一致的正整数。

核心测试覆盖已知 2×2 逆矩阵、尺寸不符、非标量输入、奇异矩阵、NaN、Infinity 和输入 COW 不变性。`tests/data/invert-matrix.mdl` 另含 2×2、两个批量 2×2 和一个 3×3 矩阵。

参考生成命令：

```bash
python tests/reference/generate_invert_matrix.py
```

PySD 3.14.2 实际运行模型，生成脚本同时使用 NumPy `linalg.inv` 独立验证每组逆矩阵，再保存 `tests/data/invert-matrix-output.csv`。生成的 `tests/data/invert-matrix.py` 保留，CTest 入口为 `test-io --suite=TestSimulationResults invertMatrixModel`。

## Profile

Release 直接运行 `profile-builtins.exe 100000 16`。`invert_matrix` 每轮求一个 16×16 单位矩阵的逆；迁移前基线与两轮 Eigen 结果：

| 实现 | 总耗时 ms | 每轮 ns | checksum | input_reads/轮 |
| --- | --- | --- | --- | --- |
| 手写 Gauss–Jordan 基线 | 1606.0045 | 16060.045 | 16 | 1 |
| Eigen FullPivLU 第 1 轮 | 351.2533 | 3512.533 | 16 | 1 |
| Eigen FullPivLU 第 2 轮 | 343.8276 | 3438.276 | 16 | 1 |

两轮 Eigen 相对基线分别减少约 78.1% 和 78.6% 耗时。每轮仍只读取一次输入，checksum 不变。每批建立 LU 分解和逆矩阵临时对象，算法复杂度为 O(n^3)；输出 QVector 在整个调用中只创建一个。该 profile 没有独立分配计数器，因此不把对象结构审查冒充精确分配次数。没有运行期名称查询、历史状态或重复输入复制；当前无需进一步优化。

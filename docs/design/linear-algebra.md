# 线性代数与 Eigen 设计

状态：已实现。`INVERT MATRIX` 使用 Eigen 完全主元 LU；实施记录见 [Eigen 矩阵运算统一重构计划](../history/2026-12-03-eigen-matrix-done.md)。

## 1. 统一边界

项目中的矩阵分解、可逆性/秩判断、求逆、线性求解及后续 Jacobian 矩阵运算统一使用 Eigen，不再新增或保留手写平行算法。普通数组逐元素运算、维度广播、下标重排和 Lookup 不属于线性代数，不因此改用矩阵类型。

Eigen 3.4.0 以 `3rdparty/eigen` submodule 固定到标签提交 `3147391d946bb4b6c68edd901f2add6ac1f31f8c`。根 CMake 为该头文件库建立轻量 `Eigen3::Eigen` 接口目标，不启用 Eigen 自身测试、可选后端或系统包探测。全新检出必须执行：

```bash
git submodule update --init --recursive
```

Eigen 主体使用 MPL2，完整第三方许可说明随子模块保留。CI 必须递归检出 submodule。

## 2. Core 值模型不变

Eigen 类型不进入 Core 公开头文件、Document、SimulationPlan、SimulationRun 或持久化格式。`qds-core` 仅私有链接 `Eigen3::Eigen`，矩阵库是求值实现细节，不是第二套模型值表示。

`ArrayValue` 继续拥有逻辑行主序、命名维度、COW 和 NA 语义。只有真正的矩阵算法在局部边界将末两维映射为 Eigen 矩阵，计算完成后立即按原行主序发布 ArrayValue；前置维度仍逐批处理。

## 3. INVERT MATRIX 实现

`INVERT_MATRIX(array,n)` 保持现有参数、输出形状、输入只读和错误通道：

1. 在 Eigen 调用前完成现有数组、正整数 n、末两维、批大小和非有限输入校验。
2. 以行主序视图读取每批 `n×n` 输入，避免手工转置或改变扁平元素顺序。
3. 使用 Eigen `FullPivLU` 进行可逆性判断并计算逆矩阵；不可求逆或输出含非有限值时，沿用现有 `INVERT MATRIX input is singular or non-finite` 失败语义。
4. 将结果写回同一批的行主序输出区间，不修改输入，不发布部分批次结果。
5. 删除旧 Gauss–Jordan 工作矩阵、主元交换、归一化和消元循环，不保留备用实现。

## 4. 验证与性能

核心测试覆盖已知逆矩阵、尺寸不符、非标量、奇异、NaN、Infinity 和输入 COW；MDL 黄金模型覆盖 2×2、批量 2×2 和 3×3，并以 PySD/NumPy 结果校验。迁移保留全部原合法场景。

`profile-builtins` 的 `invert_matrix` 保持固定输入和 checksum，记录迁移前后总耗时、每轮耗时、输入读取及分配情况。Eigen 是统一线性代数实现的正确性与维护性边界，不预设它在所有矩阵尺寸上必然更快；若出现稳定回退，记录并分析具体分解、映射或分配来源，不悄悄更换负载。

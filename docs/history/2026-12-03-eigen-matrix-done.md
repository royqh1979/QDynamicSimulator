# Eigen 矩阵运算统一重构计划

创建时间：2026-12-03 17:16:28 +0800

分支：`refactor/eigen-matrix`。

## 目标

以固定版本 Eigen 替换项目内手写线性代数算法。当前审计确认唯一实际的矩阵算法是 `INVERT MATRIX` 的 Gauss–Jordan 全求逆；迁移后矩阵分解、秩/可逆性判断和求逆统一由 Eigen 提供，不保留旧算法作为兼容路径。

## 范围

- 将 Eigen 3.4.0 以 `3rdparty/eigen` git submodule 固定到标签提交 `3147391d946bb4b6c68edd901f2add6ac1f31f8c`，保留其 MPL2 许可证。
- 根 CMake 直接加载该子模块，`qds-core` 私有链接 `Eigen3::Eigen`；公开 Core 头文件不暴露 Eigen 类型。
- CI 显式递归检出 submodule，中英文 README、环境模板和第三方参考文档给出初始化命令及来源。
- 用 Eigen `FullPivLU` 的可逆性判断和求逆替换 `Evaluation.cpp` 中手写 Gauss–Jordan 循环。
- 保留并复核现有核心、批处理、PySD/NumPy 参考和 profile 场景，补充迁移所需的数值边界断言。

## 非目标

- 不实现 FIND ZERO、Jacobian、Broyden 或任何新求解器。
- 不把普通二维数组、VECTOR 操作或 Lookup 形状改名为矩阵算法并纳入本轮。
- 不替换 ArrayValue、广播、下标、积分、随机数或通用数学函数。
- 不引入 Boost.Math、BLAS、LAPACK 或 Eigen 之外的数值依赖。
- 不以本轮为由优化无关求值路径。

## 迁移边界与不变量

- `INVERT_MATRIX(array,n)` 的签名、调用分派、输入只读和输出 ArrayValue 元数据不变。
- 末两维仍是 `n×n`，前面的维度按逻辑行主序独立批处理；输入和输出扁平顺序不变。
- 非法尺寸、非有限输入、奇异矩阵和数值求逆失败继续使用现有错误通道，不返回部分数组。
- Eigen 仅存在于求值实现的矩阵边界，不成为 Document、Plan、Run 或持久化的第二套值表示。
- 旧 Gauss–Jordan 代码完整删除，不保留可切换实现或平行矩阵工具。

## 方法

1. 固定现有参考结果和 `profile-builtins` 的 `invert_matrix` 基线，记录耗时、checksum、输入读取和分配行为。
2. 接入固定 Eigen 子模块并验证独立配置，更新 CI 与构建文档。
3. 在矩阵边界以行主序映射构造 Eigen 视图，使用 `FullPivLU` 完成可逆性检查和求逆，再按原行主序发布 ArrayValue。
4. 运行核心专项和 MDL/NumPy 黄金结果，检查主元交换、批处理、奇异/非有限、尺寸错误及输入 COW 不变性。
5. 运行同场景 Release profile，审查耗时、分配和输入读取；出现回退时保留结果并分析，不把库名等同于性能收益。
6. 依次完成 Release、Debug 的 `all-test-targets` 与 `ctest --output-on-failure`，再检查旧算法、构建依赖、文档和工作区残留。

## 验收

- 全新递归检出可直接配置，CI 三个平台均显式取得 Eigen；无需系统安装 Eigen。
- 所有现有矩阵正常、边界和错误场景通过，参考数值保持项目既有容差与语义。
- `Evaluation.cpp` 不再含手写矩阵消元、主元和求逆循环。
- 可重复 profile 记录迁移前后总耗时、归一化耗时、checksum、读取和分配结论。
- Release 后 Debug 全量回归通过，完成自我审核后停止等待用户评审；未经另行批准不提交、合并或推送。

## 实施记录

- 在标准 `R:/build-zhichangsim-qt5-release` 重新配置旧实现，固定 MinGW GCC 8.1.0、Qt 5.15.18 static Release。`profile-builtins.exe 100000 16` 的 `invert_matrix` 基线为 1606.0045 ms、16060.045 ns/次，checksum 16，input_reads 1。
- Eigen 3.4.0 子模块固定到 `3147391d946bb4b6c68edd901f2add6ac1f31f8c`。最初直接 `add_subdirectory` 会配置 Eigen 自身测试、Fortran 和大量可选依赖，已改为仅提供头文件路径的 `qds-eigen`/`Eigen3::Eigen` 接口目标；项目仍只启用 CXX，不构建上游测试。
- `INVERT MATRIX` 使用行主序 Eigen Map 和 `FullPivLU`，保留原尺寸、批处理、输入只读和错误通道；旧 Gauss–Jordan 循环已删除。核心专项新增 Infinity 拒绝断言。
- `test-array-evaluation invertMatrix` 与 `test-simulation-results invertMatrixModel` 均通过，包含 2×2、批量 2×2、3×3、PySD/NumPy 参考、奇异、NaN、Infinity 和 COW 场景。
- 两轮 Eigen Release profile 分别为 351.2533/343.8276 ms、3512.533/3438.276 ns/次，较基线减少约 78.1%/78.6%；checksum 和 input_reads 不变。结果与分配边界已写入 `docs/profile/invert-matrix.md`。
- Release 与 Debug 的 `all-test-targets` 和 CTest 均为 28/28 通过。自我审核确认公开 Core 头文件无 Eigen 类型、旧手写矩阵消元无残留、子模块固定在 3.4.0，未引入 Boost.Math 或其它数值依赖；完成本阶段，停止等待用户评审。

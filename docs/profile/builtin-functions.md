# 内置函数验证与 Profile

## XIDZ / ZIDZ

`XIDZ(A,B,X)` 在 B=0 时返回 X，否则返回 A/B；`ZIDZ(A,B)` 在 B=0 时返回 0，否则返回 A/B。标量分母直接选择，数组分母先计算等零条件再逐元素选择，保持普通除法的 IEEE Inf/NaN 语义和维度广播规则。

验证覆盖：

- 标量零/非零分母、XIDZ 回退值和非法参数个数；
- 数组零/非零分母、左右标量、ArrayValue 输出；
- `tests/data/safe-division.mdl` 的 PySD 逐时刻输出比对，测试入口为 `test-simulation-results safeDivisionModel`。

PySD 参考生成工具保留在 `tests/reference/generate_safe_division.py`，依赖本机 PySD 3.14.2。重新生成：

```bash
python tests/reference/generate_safe_division.py
```

输出写入 `tests/data/safe-division-output.csv`，包含 Time 列；参考文件不是手工填写的预期值。

Release profile：

```bash
cmake --build <RELEASE_BUILD_DIR> --target profile-builtins --parallel
<RELEASE_BUILD_DIR>/tests/profile/profile-builtins.exe 1000000 16
<RELEASE_BUILD_DIR>/tests/profile/profile-builtins.exe 1000000 4
```

每次迭代同时执行两个 XIDZ 和两个 ZIDZ，覆盖零/非零分母；数组场景对每个元素执行。结果：

| 场景 | 迭代数 | 总耗时 ms | 每次迭代 ns | checksum |
| --- | ---: | ---: | ---: | ---: |
| scalar，16 维上下文 | 1000000 | 1354.8986 | 1354.899 | 11 |
| array，16 元素 | 1000000 | 3866.6389 | 3866.639 | 248 |
| scalar，4 维上下文 | 1000000 | 1380.1953 | 1380.195 | 11 |
| array，4 元素 | 1000000 | 3807.1098 | 3807.110 | 38 |

数组结果同时验证数值正确性和分配路径，不以标量结果代替数组校验。后续内置函数在同一工具中增加独立场景，避免只测总运行时间而忽略具体语义。

## INITIAL / INIT

`INITIAL(A)`（Vensim）和 `INIT(A)`（XMILE）在初始化阶段计算 A，之后只读取 Run 内缓存。每个公式调用点和数组元素拥有独立状态槽；条件短路未执行的节点也在首轮变量初始化后、运行期开始前补算。编译器直接登记 InitialNode，不在初始化时再次扫描完整 AST，普通变量/数组运行循环不包含 INITIAL 检查。

验证覆盖：

- 标量、派生表达式、INIT 别名、Euler/RK4；
- Apply-to-All、显式数组元素和数组条件短路的作用域；
- 随机参数每次 Run 仅初始化采样一次，运行期不重复取样；
- 未初始化运行期访问和带状态宏的错误；
- `tests/data/initial-function.mdl` 的 PySD 逐时刻比对，包含初始化时未进入分支、TIME=1 后才启用的 INITIAL。

PySD 3.14.2 参考生成：

```bash
python tests/reference/generate_initial_function.py
```

脚本输出 `tests/data/initial-function-output.csv`，包含 Time 列，不手工填写参考值。条件分支参考在 TIME=1 后为 -1，而同时刻 Input 已为 4，用于防止把首次运行期调用误当初始化。

Release profile 与 XIDZ/ZIDZ 共用 `profile-builtins`：

```bash
cmake --build <RELEASE_BUILD_DIR> --target profile-builtins --parallel
<RELEASE_BUILD_DIR>/tests/profile/profile-builtins.exe 1000000 16
<RELEASE_BUILD_DIR>/tests/profile/profile-builtins.exe 1000000 4
```

INITIAL 的计时只包含初始化后的缓存读取，不含一次性编译和初始化。`input_reads` 是整个 profile 的参数读取总数；计时结束后再次检查该值没有增长。数组一轮遍历全部元素，因此归一化耗时是一轮而非单个元素。

| 场景 | 迭代数 | 总耗时 ms | 每轮 ns | checksum | input_reads |
| --- | ---: | ---: | ---: | ---: | ---: |
| initial_scalar，16 维上下文 | 1000000 | 5.8580 | 5.858 | 3 | 1 |
| initial_array，16 元素 | 1000000 | 83.1356 | 83.136 | 136 | 16 |
| initial_scalar，4 维上下文 | 1000000 | 5.8053 | 5.805 | 3 | 1 |
| initial_array，4 元素 | 1000000 | 23.1316 | 23.132 | 10 | 4 |

### 对原有执行路径的影响

在本分支修改前先运行同一 Release 构建目录中的旧可执行文件取得基线，再复用该目录构建和复测，不新建一次性构建目录。安全除法对比：

| 场景 | 修改前 ns/轮 | 最终 ns/轮 | checksum |
| --- | ---: | ---: | ---: |
| safe_division_scalar，16 维上下文 | 1355.153 | 1269.875 | 11 |
| safe_division_array，16 元素 | 3807.209 | 3645.344 | 248 |

普通仿真 `profile-simulation 1000` 对比：

| 场景 | 修改前 | 最终 | 单位 | checksum |
| --- | ---: | ---: | --- | --- |
| Euler | 357.402 | 381.309 | ms/1000 Run | 2.09592e+07 |
| RK4 | 1293.210 | 1328.910 | ms/1000 Run | 2.20265e+07 |
| 数组 Euler | 7746.880 | 7897.370 | ms/1000 Run | 2.87121e+67 |
| 时间输入 | 721.380 | 732.357 | ms/1000 Run | 6000 |
| 随机函数 | 1538.850 | 1550.840 | ms/1000 Run | 18922.6 |

Delay `profile-delay 100 1000 16` 对比：

| 场景 | 修改前 ns/element-step | 最终 ns/element-step | 运行期分配变化 |
| --- | ---: | ---: | --- |
| material_n_array | 286.756 | 300.053 | 无 |
| information_n_array | 232.724 | 246.077 | 无 |

所有 Delay checksum 与运行期分配数保持不变。每 100 次编译的对象存储统计增加约 1600 字节，来自 CompiledFormula 的 INITIAL 指针列表对象；编译分配次数不增加，运行期分配字节数不增加。

审查过程中消除了三类冗余：无 INITIAL 模型的完整 AST 预扫描、公共变量/数组循环中的初始化阶段检查，以及 Delay 求值入口的 INITIAL 类型分支。最终使用独立 InitialNode 和单独初始化收尾调度，不为普通变量保存双份初始/当前值。上表仍保留约 2–6% 的计时差异；现有点计数和分配数据未显示新的运行期重复求值或分配，尚不能把剩余差异全部归因于某项新增指令，因此不做无热点证据的进一步算法调整。

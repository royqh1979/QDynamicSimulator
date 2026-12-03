# 内置函数验证与 Profile

## XIDZ / ZIDZ

`XIDZ(A,B,X)` 在 B=0 时返回 X，否则返回 A/B；`ZIDZ(A,B)` 在 B=0 时返回 0，否则返回 A/B。标量分母直接选择，数组分母先计算等零条件再逐元素选择，保持普通除法的 IEEE Inf/NaN 语义和维度广播规则。

验证覆盖：

- 标量零/非零分母、XIDZ 回退值和非法参数个数；
- 数组零/非零分母、左右标量、ArrayValue 输出；
- `tests/data/safe-division.mdl` 的 PySD 逐时刻输出比对，测试入口为 `test-io --suite=TestSimulationResults safeDivisionModel`。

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
| scalar，16 维上下文 | 1000000 | 1262.0369 | 1262.037 | 11 |
| array，16 元素 | 1000000 | 3206.6122 | 3206.612 | 248 |
| scalar，4 维上下文 | 1000000 | 1262.9923 | 1262.992 | 11 |
| array，4 元素 | 1000000 | 3101.1143 | 3101.114 | 38 |

数组结果同时验证数值正确性和分配路径，不以标量结果代替数组校验。后续内置函数在同一工具中增加独立场景，避免只测总运行时间而忽略具体语义。

## INITIAL / INIT

`INITIAL(A)`（Vensim）和 `INIT(A)`（XMILE）在初始化阶段计算 A，之后只读取 Run 内缓存。每个公式调用点和数组元素拥有独立状态槽；条件短路未执行的节点也在首轮变量初始化后、运行期开始前补算。编译器直接登记 CachedValueNode 的 Initial 调用，不在初始化时再次扫描完整 AST，普通变量/数组运行循环不包含 INITIAL 检查。REINITIAL 复用同一协议，当前没有 resumed run 差异。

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
| initial_scalar，16 维上下文 | 1000000 | 6.4715 | 6.472 | 3 | 1 |
| initial_array，16 元素 | 1000000 | 108.2128 | 108.213 | 136 | 16 |
| initial_scalar，4 维上下文 | 1000000 | 6.3759 | 6.376 | 3 | 1 |
| initial_array，4 元素 | 1000000 | 26.0772 | 26.077 | 10 | 4 |
| reinitial_scalar，16 维上下文 | 1000000 | 6.3895 | 6.390 | 3 | 1 |
| reinitial_array，16 元素 | 1000000 | 107.7399 | 107.740 | 136 | 16 |
| reinitial_scalar，4 维上下文 | 1000000 | 7.0547 | 7.055 | 3 | 1 |
| reinitial_array，4 元素 | 1000000 | 26.1768 | 26.177 | 10 | 4 |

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

审查过程中消除了三类冗余：无 INITIAL 模型的完整 AST 预扫描、公共变量/数组循环中的初始化阶段检查，以及 Delay 求值入口的 INITIAL 类型分支。最终使用 CachedValueNode 和单独初始化收尾调度，不为普通变量保存双份初始/当前值。上表仍保留约 2–6% 的计时差异；现有点计数和分配数据未显示新的运行期重复求值或分配，尚不能把剩余差异全部归因于某项新增指令，因此不做无热点证据的进一步算法调整。

## SAMPLE IF TRUE

`SAMPLE IF TRUE(condition,input,initial)` 必须作为整个右端公式。条件为真时读取并更新 input；条件为假且尚未采样时才读取 initial；其余保持路径只读取条件和缓存。数组元素分别保存状态，RK 中间阶段允许更新，Run 只保存完整 DT 的结果。

验证覆盖 SDXorg `sample_if_true` 和自定义标量模型的 PySD 逐时刻输出，以及条件保持、初始化真假、Apply-to-All、显式元素、Euler/RK4、非法嵌套和带状态宏。参考生成脚本保留为：

```bash
python tests/reference/generate_sample_if_true.py
python tests/reference/generate_sample_if_true_scalar.py
```

`profile-builtins` 的 `sample_hold` 和 `sample_update` 场景分别测量保持与持续更新；计时前先完成初始化，因此计时期间的 initial_reads 必须为 0。最终结果：

| 场景 | 迭代数 | 每轮 ns | checksum | condition_reads | input_reads | initial_reads |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| sample_hold_scalar，16 维上下文 | 1000000 | 39.588 | -1 | 1000000 | 0 | 0 |
| sample_update_scalar，16 维上下文 | 1000000 | 55.606 | 3 | 1000000 | 1000000 | 0 |
| sample_hold_array，16 元素 | 1000000 | 600.628 | -16 | 16000000 | 0 | 0 |
| sample_update_array，16 元素 | 1000000 | 1010.239 | 48 | 16000000 | 16000000 | 0 |
| sample_hold_scalar，4 维上下文 | 1000000 | 39.794 | -1 | 1000000 | 0 | 0 |
| sample_update_scalar，4 维上下文 | 1000000 | 57.202 | 3 | 1000000 | 1000000 | 0 |
| sample_hold_array，4 元素 | 1000000 | 159.143 | -4 | 4000000 | 0 | 0 |
| sample_update_array，4 元素 | 1000000 | 262.944 | 12 | 4000000 | 4000000 | 0 |

初次实现即使返回标量或当前数组元素，也会创建并预留 `QVector<double>`。读取次数和热点时间表明这是不必要的每轮分配；现仅完整数组返回路径创建结果容器，单值路径直接返回缓存。修改前后同场景对比：

| 场景 | 修改前 ns/轮 | 修改后 ns/轮 | 降幅 |
| --- | ---: | ---: | ---: |
| sample_hold_scalar，16 维上下文 | 67.584 | 39.588 | 41.4% |
| sample_update_scalar，16 维上下文 | 83.760 | 55.606 | 33.6% |
| sample_hold_array，16 元素 | 1076.620 | 600.628 | 44.2% |
| sample_update_array，16 元素 | 1510.983 | 1010.239 | 33.1% |

所有 checksum 和读取次数保持不变，SAMPLE/PREVIOUS 的专项及参考结果测试通过。

## PREVIOUS / REINITIAL

`PREVIOUS(variable,initial)` 在首个 DT 使用 initial，之后返回上一完整 DT 的变量值。每个完整 DT 只推进一次，RK 中间阶段不推进；整步推进前重新选择本 DT 已完成的值表，不能读取最后一个 RK 阶段的临时工作区。REINITIAL 与 INITIAL 共用初始化缓存，当前没有 resumed run 差异。

PySD 3.14.2 对 PREVIOUS 和 DELAY 参考替代模型均抛出 `NotImplementedError`，REINITIAL 也没有可用参考实现，因此不伪造 PySD 输出。`tests/data/previous-reinitial.mdl` 与 `previous-reinitial-output.csv` 按 XMILE 第 3.5.6 节和 Vensim REINITIAL 协议编写，覆盖首 DT、后续 DT、条件短路、数组和 REINITIAL 常量性；核心测试另以 `input=TIME` 区分 RK 阶段值和完整 DT 值。

`profile-builtins` 的 PREVIOUS 计时只包含初始化后的缓存读取，输入和初始表达式读取均为 0：

| 场景 | 迭代数 | 每轮 ns | checksum | input_reads | initial_reads |
| --- | ---: | ---: | ---: | ---: | ---: |
| previous_scalar，16 维上下文 | 1000000 | 7.377 | 3 | 0 | 0 |
| previous_array，16 元素 | 1000000 | 106.369 | 136 | 0 | 0 |
| previous_scalar，4 维上下文 | 1000000 | 7.039 | 3 | 0 | 0 |
| previous_array，4 元素 | 1000000 | 26.446 | 10 | 0 | 0 |

## 完整 DT 分阶段对照

`profile-simulation 1000` 的 breakdown 使用相同的两变量框架和 1000 个 DT，分别记录 1000 次编译及运行。`cached_framework_2` 是 `input=TIME`、`output=input` 的对照；self-time 用场景总运行时间减去该对照，不把 inclusive 阶段相加。

| 场景 | 1000 次编译 ms | 1000 次运行 ms | ns/Run | checksum |
| --- | ---: | ---: | ---: | --- |
| cached_framework_2 | 3.3475 | 179.6125 | 179612.500 | 20 |
| sample_update | 4.6178 | 232.9499 | 232949.900 | 20 |
| sample_hold | 4.9076 | 211.5817 | 211581.700 | 17 |
| previous | 4.5030 | 206.8907 | 206890.700 | 19.99 |
| reinitial | 3.9215 | 173.9045 | 173904.500 | 10 |

去除 QVector 分配前，同口径对照/更新/保持分别为 177.6692、272.7899、246.8331 ms；分配优化后的 SAMPLE 增量由约 95.1/69.2 ns/DT 降为 53.3/32.0 ns/DT。PREVIOUS 相对对照约 27.3 ns/DT，包含缓存读取、一次首参数读取和整步提交；REINITIAL 与对照的差异处于计时噪声范围。读取计数未发现重复公式求值，代码审查未发现新的状态复制或历史序列分配，因此不增加额外索引或改写执行框架。

## COSH / SINH / TANH

三个函数直接复用现有纯函数 elementwise 映射，支持标量和数组，inlineSafe 为 true，不需要 Run 状态或缓存。`tests/data/hyperbolic.mdl` 使用 PySD 3.14.2 生成 `hyperbolic-output.csv`，生成脚本为 `tests/reference/generate_hyperbolic.py`；CTest 入口为 `test-io --suite=TestSimulationResults hyperbolicModel`。核心测试另覆盖零点、双曲恒等式和 TANH 与 SINH/COSH 的关系，数组测试覆盖全部元素和布局。

Release 两轮命令：

```bash
profile-builtins.exe 100000 16
```

| 场景 | 候选 1 总耗时 ms | 候选 2 总耗时 ms | 每轮 ns | checksum |
| --- | ---: | ---: | --- | --- |
| hyperbolic_scalar | 19.3595 | 19.0969 | 193.595 / 190.969 | 2.1108384279632553 |
| hyperbolic_array，16 元素 | 270.3851 | 268.8253 | 2703.851 / 2688.253 | 51.461590336177025 |

两轮 checksum 与 PySD 参考一致，未出现重复求值或状态分配。该功能不需要进一步优化。

工具兼容修正：`profile-builtins` 原有的三个 CachedValuePlan 局部对象仍按旧 const 指针接口编译失败；仅将工具的局部对象改为与当前 EvaluationContext 一致的非 const 指针目标，不修改生产接口或状态协议。

## GAMMA LN

`GAMMA_LN(x)` 使用正数输入的 `std::lgamma`；非正数返回 NaN，沿用现有非有限值失败语义。函数支持标量/数组，inlineSafe 为 true，无 Run 状态。

PySD 3.14.2 实测将该函数翻译为 `not_implemented_function("gamma_ln")`，运行抛出 NotImplementedError，因此不声称经过 PySD 数值验证。`tests/reference/generate_gamma_ln.py` 改用 SciPy `scipy.special.gammaln` 生成 `tests/data/gamma-ln-output.csv`，同时覆盖直接 GAMMA LN 和 EXP(GAMMA_LN(N+1)) 的阶乘关系。[GAMMA LN](https://www.vensim.com/documentation/fn_gamma_ln.html) 公开文档用于确认定义域和用途；MDL 导入将 GAMMA LN 映射为 gamma_ln。

Release 两轮 `profile-builtins.exe 100000 16`：

| 场景 | 两轮总耗时 ms | 两轮每轮 ns | checksum |
| --- | --- | --- | --- |
| gamma_ln_scalar | 7.4174 / 7.3811 | 74.174 / 73.811 | 1.7917594692267347 |
| gamma_ln_array，16 元素 | 72.4952 / 74.4831 | 724.952 / 744.831 | 177.19788651183487 |

初版绝对 1e-9 校验在十万次累加后暴露约 1.3e-9 的浮点累加误差；保留实际值诊断，并将校验改为随校验和幅值缩放，未修改参考结果。两轮输出一致，无新增状态或重复求值。

## INTEGER / QUANTUM

INTEGER 按公开 [INTEGER](https://www.vensim.com/documentation/fn_integer.html) 文档向零截断，与现有 INT 的向下取整分离。QUANTUM(A,B) 在 B>0 时返回 `B*trunc(A/B)`，B≤0 时返回 A；支持标量/数组和 inlineSafe，无状态。`tests/data/integer-quantum.mdl` 使用 PySD 3.14.2 生成参考序列，脚本为 `tests/reference/generate_integer_quantum.py`，CTest 入口为 `test-io --suite=TestSimulationResults integerQuantumModel`。

两轮 `profile-builtins.exe 100000 16`：

| 场景 | 两轮总耗时 ms | 每轮 ns | checksum |
| --- | --- | --- | --- |
| integer_quantum_scalar | 12.8686 / 13.2837 | 128.686 / 132.837 | 115 |
| integer_quantum_array，16 元素 | 135.1906 / 131.3617 | 1351.906 / 1313.617 | 192 |

零点、负数、B≤0、数组和参数个数均有测试；checksum 与 PySD 一致，无新增状态或重复求值。

## PROD / VMAX / VMIN / ELMCOUNT

PROD 复用现有数组 reduce，标量保持原值、数组按全部元素乘积归约；VMAX/VMIN 直接共享 MAX/MIN 的 FunctionId；ELMCOUNT 直接读取 Dimension 元素数，不先求值维度表达式。全部无状态且 inlineSafe。

`tests/data/array-aggregation.mdl` 覆盖数组乘积、最大/最小值和维度计数。PySD 3.14.2 将 PROD(values) 翻译为 `prod(values(), dim=[])`，产生逐元素恒等结果，与 Vensim 文档的全元素乘积不一致，因此不作为该语义参考。`tests/reference/generate_array_aggregation.py` 改用 NumPy prod/max/min/len 生成参考，生成 Python 仍保留该 PySD 行为供审查。

两轮 `profile-builtins.exe 100000 16` 的 `array_aggregation` 场景同时执行 PROD、VMAX、VMIN、ELMCOUNT：

| 两轮总耗时 ms | 两轮每轮 ns | checksum |
| --- | --- | --- |
| 53.8098 / 53.6400 | 538.098 / 536.400 | 20922789888013.23 |

数组、非法输入和参数个数测试通过；没有新增状态或重复求值。全量 Release/Debug 按本轮批次安排统一执行。

## LOG 任意底对数

`LOG(X,Y)` 使用 `LN(X)/LN(Y)`，真数必须大于 0，底数必须大于 0 且不等于 1。原单参数 LOG、LN 和 LOG10 路径保持不变。

`test-formula --suite=TestEvaluation constantsAndMath` 覆盖官方 LOG(4,2)=2、LOG(4,16)=0.5、LOG(POWER(A,Y),A)=Y 和非法定义域；`TestArrayEvaluation arrayFunctions` 覆盖数组，`TestSimulation powerModuloFunction` 覆盖宏、Euler/RK4 和非法底数失败。

`profile-builtins.exe 100000 16` 新增 log_base_scalar/array，实测约 112–120 ns/次和 998–1011 ns/次，checksum 分别为 2 和 44.250140469926819。全部既有场景 checksum 不变。基线中的 modulo、vector_select 和 previous_array 异常高值经同目录复测及历史同场景对照确认不是 LOG 回退，其余旧场景未见稳定异常。

Debug 全量 CTest 31/31 通过；Release 全部核心、公式、仿真、状态函数和 IO 数值测试通过。

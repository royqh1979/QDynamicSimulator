# 带输出宏回退分析与输出位置映射

## 1. 对照边界

- 原基线：`64902ae`，主公式和输出公式分离，使用 OutputReferenceStack。
- 修改前候选：`b395514`，统一 MacroEquation，运行时用 `outputPosition()` 线性搜索 `m_outputEquations`。
- 修改后候选：Plan 直接保存 `equation index → output position`，删除正向表和运行时搜索。
- Windows 11、GCC 8.1.0、Qt 5.15.18 静态 Release，`-O3 -DNDEBUG`。
- 所有场景 checksum 不变；生产代码对照使用干净提交工作树，profile 场景修改不改变生产实现。

运行命令：

```bash
cmake --build <RELEASE_BUILD_DIR> --target profile-output-parameters --parallel
<RELEASE_BUILD_DIR>/tests/profile/profile-output-parameters.exe 1000 1000 macro_with_output
<RELEASE_BUILD_DIR>/tests/profile/profile-output-parameters.exe 1000 1000 without_invoke
<RELEASE_BUILD_DIR>/tests/profile/profile-output-parameters.exe 1000 1000 macro_without_outputs
<RELEASE_BUILD_DIR>/tests/profile/profile-output-parameters.exe 1000 1000 without_invoke_single
<RELEASE_BUILD_DIR>/tests/profile/profile-output-parameters.exe 1000 1000 macro_with_two_outputs
<RELEASE_BUILD_DIR>/tests/profile/profile-output-parameters.exe 1000 1000 without_invoke_two_outputs
```

同类命令覆盖 3、4、5 个输出。`without_invoke*` 使用等价直写公式；输出场景的主返回均为 `x * 2`，每个输出均为 `x`，用于分离 invoke、通用宏调用和输出路径。

## 2. 早期证据的修正

- gprof 的 `_mcount_private` 与 `__fentry__` 占约 72%～76% 时间，不能把其 self-time 当作普通 Release 的精确函数耗时。
- gprof 报告 `Dimension::findElement()` 和 `ArrayValue::values()` 各增加约一千万次调用；在同一个 `-pg` 可执行文件上对两个入口设置 GDB 断点并运行完整 `1000 × 1000 macro_with_output`，两边均未命中，checksum 均为 33。这两项是调用弧/符号归属错误，已排除。
- 只有输出、没有内部局部变量时，候选每次宏调用不分配堆内存。候选每 Run 10 次分配，原基线 11 次，不随步数增长。
- 两边同时调整函数或循环对齐后差距会变化，但对齐候选与原始基线相比仍然较慢，不能用对齐实验宣称根因或收益。
- 多输出计时没有形成干净的线性或二次曲线，不能只凭 `outputPosition()` 的复杂度推断全部回退。

## 3. invoke 与非 invoke 差分

干净生产提交各运行 12 轮，每轮同时测量带宏和等价直写公式，并轮换执行顺序。

带一个输出：

| 项目 | 基线 | 修改前候选 |
| --- | ---: | ---: |
| 带输出宏 ns/步 | 296.364 | 300.676 |
| 非 invoke ns/步 | 281.964 | 279.487 |
| invoke 增量 ns/步 | +14.400 | +21.189 |

候选非 invoke 约快 0.88%，但 invoke 增量多 6.789 ns/步，12 轮增量差均为正，问题收窄到输出相关调用路径。

无输出：

| 项目 | 基线 | 修改前候选 |
| --- | ---: | ---: |
| 无输出宏 ns/步 | 261.241 | 253.765 |
| 非 invoke ns/步 | 226.298 | 223.014 |
| invoke 增量 ns/步 | +34.943 | +30.752 |

候选通用宏调用增量反而少 4.192 ns/步，12 轮中 11 轮为该方向。因此回退不是通用 invoke、Runner 或历史记录整体退化。

## 4. 编译期输出位置映射

修改前 `CompiledMacroDefinition` 保存 `output position → equation index`，Setup 却需要 `equation index → output position`，所以每个输出方程每次调用都线性搜索。修改后只保存运行时实际需要的反向映射和输出数量；非输出条目使用哨兵值。没有新增第二套平行表示，也没有改变 ValueSlot、输出目标或方程执行顺序。

单输出 12 轮三方交替结果：

| 原基线 | 修改前候选 | 修改后候选 |
| ---: | ---: | ---: |
| 297.855 | 309.573 | 308.375 |

修改后相对修改前约 **-0.39%**，相对原基线仍约 **+3.53%**。另一组六轮单输出对照为 309.131→306.679 ns/步，约 **-0.79%**。因此该修改有小幅收益，但不是单输出差异的全部根因。

多输出六轮结果：

| 输出数 | 修改前 ns/步 | 修改后 ns/步 | 变化 |
| ---: | ---: | ---: | ---: |
| 1 | 309.131 | 306.679 | -0.79% |
| 2 | 337.104 | 332.844 | -1.26% |
| 3 | 378.517 | 369.222 | -2.46% |
| 4 | 404.253 | 392.344 | -2.95% |
| 5 | 429.031 | 416.237 | -2.98% |

收益随输出数增加而扩大，符合消除重复查找的方向，但不把早期非线性结果强行拟合成复杂度证明。

## 5. 保留场景与后续边界

`profile-output-parameters` 保留：

- 无输出/带输出宏及等价非 invoke 场景；
- 1～5 个输出及对应直写公式；
- 内部局部变量、DELAYP、Euler/RK4；
- 编译/运行时间、checksum、分配次数和分配字节。

输出位置映射已消除一类明确冗余。剩余单输出差异尚未完全定位，不能宣称整个 4.3% 回退已经解决。详细分析过程和错误结论修正见 [重构记录](../history/2026-11-30-macro-output-overhead.md)。

# 宏引用角色重构性能记录

## 场景

对照为 `c428306`，候选将 LocalReferenceNode 分为 MacroParameter/MacroLocal，删除 m_writableLocals 和通用 ExecutionStack::value()。普通 Release、GCC 8.1.0、Qt 5.15.18，1000 次 Run × 1000 步，两边换序执行 12 轮。

```bash
cmake --build <RELEASE_BUILD_DIR> --target profile-output-parameters --parallel
<RELEASE_BUILD_DIR>/tests/profile/profile-output-parameters.exe 1000 1000 macro_without_outputs
<RELEASE_BUILD_DIR>/tests/profile/profile-output-parameters.exe 1000 1000 macro_with_output
<RELEASE_BUILD_DIR>/tests/profile/profile-output-parameters.exe 1000 1000 without_invoke
```

## 首轮与修正

首轮均值为无输出 +3.92%、单输出 +1.42%、非 invoke +2.59%。审查发现 Release 仍计算仅用于 Debug 断言的 Frame 参数/方程数量，随后把这些计算移入 `#ifdef QT_DEBUG`，不改变角色或执行语义。

## 全量访问器分派结果

| 场景 | 对照 ns/步 | 重构后 ns/步 | 变化 |
| --- | ---: | ---: | ---: |
| 无输出宏 | 258.676 | 269.954 | +4.36% |
| 单输出宏 | 306.454 | 309.407 | +0.96% |
| 非 invoke | 285.794 | 294.898 | +3.19% |

该版本让 LocalReference 也按 Kind 选择 directValue/slotValue，回退较大，因此没有保留为最终读取协议。

## 保留通用 value 的最终结果

MacroParameter/MacroLocal 继续负责语义和可写性，LocalReference 恢复原通用 `value()`；已知类型的普通内置实参仍使用 directValue，输出和内部变量写回仍使用 slotValue。12 轮均值：

| 场景 | 对照 ns/步 | 最终结构 ns/步 | 变化 |
| --- | ---: | ---: | ---: |
| 无输出宏 | 260.365 | 265.171 | +1.85% |
| 单输出宏 | 310.430 | 309.817 | -0.20% |
| 非 invoke | 287.846 | 291.778 | +1.37% |

以上为 `#ifdef QT_DEBUG` 统一后重新执行的 5 批、每批 8 轮总体均值。无输出场景五批均为正，范围 +1.42%～+2.07%；单输出为 -1.71%～+0.71%；非 invoke 为 +0.76%～+1.69%。保留通用 value 比全量访问器分派更快，尤其无输出路径。非 invoke 不受宏角色分派影响却也变化，不能把全部差异归因于新 Kind；单输出总体差异已落入轮次波动范围，仍不宣称性能收益。最终结构保留分类和明确的写回/实参访问器，不为了统一形式而强制所有读取走同一接口。

过程、功能验证和完整回归见 [重构记录](../history/2026-11-30-macro-reference-roles-done.md)。

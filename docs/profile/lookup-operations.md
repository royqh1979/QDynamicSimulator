# Lookup 操作与 WITH LOOKUP Profile

## 范围

LookupDefinition 新增 EXTRAPOLATE、FORWARD、BACKWARD、分段 AREA、INVERT 和 SLOPE 操作。INVERT 按 x 顺序选择首个反解，平台段取左端，域外返回 NA；SLOPE 在内部顶点取前后斜率平均，域外 mode 0/1/-1 分别为零/最近段/NA。官方 SLOPE 文字与示例数值存在不一致，测试使用明确的分段文字规则，不采用矛盾的示例数值作为黄金结果。Compiler 使用现有 LookupCallNode 保存操作 FunctionId 和 Plan 内 Lookup 指针，不新增 AST NodeType；求值支持标量及适用数组输入。AREA 在域外夹取端点，连续定义使用分段梯形，离散定义使用分段矩形，反向区间返回负面积。

公开 LOOKUP 文档提供 FORWARD/BACKWARD/EXTRAPOLATE/AREA 的官方示例。INVERT 和 SLOPE 已实现 `:NA:` 域外语义；VECTOR LOOKUP 其余模式仍留在 Data/NA 后续阶段。

MDL 导入新增独立数值 Lookup 和 WITH LOOKUP 内联表。内联表转换为唯一内部 Lookup 及普通调用；`tests/data/with-lookup.mdl` 已由 PySD 3.14.2 验证输出，脚本为 `tests/reference/generate_with_lookup.py`。

## Profile

两轮 Release 命令：

```bash
profile-builtins.exe 100000 16
```

`lookup_operations` 每次执行 AREA、FORWARD、BACKWARD、EXTRAPOLATE 各一次：

| 两轮总耗时 ms | 两轮每轮 ns | checksum |
| --- | --- | --- |
| 79.0530 / 79.2582 | 790.530 / 792.582 | 8.5 |

所有结果、数组输入和非法 Lookup 引用测试通过；没有新增状态、历史或重复表复制。当前无需进一步优化。

新增 `lookup_na_operations`，每次执行一次 INVERT 和一次 SLOPE，checksum 为 1：

| 两轮总耗时 ms | 两轮每轮 ns | checksum |
| --- | --- | --- |
| 75.6203 / 74.5376 | 756.203 / 745.376 | 1 |

原 `lookup_operations` 同轮为 109.6662/106.3301 ms，checksum 8.5，与既有基线一致。新增测试另覆盖非单调首个反解、离散表、平台/域外 NA、顶点平均斜率、域外三种 mode、数组和非法 mode。

最终 Release 与 Debug 均构建 `all-test-targets`，CTest 各 31/31 通过；`git diff --check` 通过。

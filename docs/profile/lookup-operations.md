# Lookup 操作与 WITH LOOKUP Profile

## 范围

LookupDefinition 新增 EXTRAPOLATE、FORWARD、BACKWARD 和分段 AREA 操作。Compiler 使用现有 LookupCallNode 保存操作 FunctionId 和 Plan 内 Lookup 指针，不新增 AST NodeType；求值支持标量及适用数组输入。AREA 在域外夹取端点，连续定义使用分段梯形，离散定义使用分段矩形，反向区间返回负面积。

公开 LOOKUP 文档提供 FORWARD/BACKWARD/EXTRAPOLATE/AREA 的官方示例。INVERT 和 SLOPE 的域外/重复点结果要求 `:NA:`，移入 Data/NA 阶段，不用 NaN 或普通失败冒充。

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

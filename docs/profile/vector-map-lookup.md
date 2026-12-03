# VECTOR ELM MAP / VECTOR LOOKUP 验证与 Profile

## 协议与参考

[VECTOR ELM MAP](https://www.vensim.com/documentation/fn_vector_elm_map.html) 和 [VECTOR LOOKUP](https://www.vensim.com/documentation/fn_vector_lookup.html) 公开文档是协议来源。ELM MAP 使用相对源下标的零基平坦偏移；VECTOR LOOKUP 以最后一维作为等距 Lookup 的 y 值，mode 0–9 已覆盖，包含反解、斜率及其外推和 `:NA:` 结果。

`tests/data/vector-map-lookup.mdl` 覆盖标量/数组偏移、二维平坦映射、普通/AREA/BACKWARD/EXTRAPOLATE/FORWARD、外推 AREA 和二维逐行 Lookup。PySD 3.14.2 对两个函数均生成 `not_implemented_function`，且不支持本模型使用的数字下标，不能提供数值参考；保留的 `tests/data/vector-map-lookup.py` 仅用于审查该限制，不作为通过证据。

独立 NumPy 参考生成命令：

```bash
python tests/reference/generate_vector_map_lookup.py
```

脚本写入 `tests/data/vector-map-lookup-output.csv`，CTest 入口为 `test-io --suite=TestSimulationResults vectorMapLookupModel`。核心测试另覆盖非整数/越界 offset、输入 COW 不变性、非首元素、非法范围/mode、NA 输入和逐行输出布局；参考模型新增 mode 5/6/8/9 的反解、斜率、外推和 NA。

## Profile

Release 直接运行两轮：

```bash
profile-builtins.exe 100000 16
```

| 场景 | 两轮总耗时 ms | 两轮每轮 ns | checksum | input_reads/轮 |
| --- | --- | --- | --- | --- |
| vector_elm_map | 66.6063 / 65.7991 | 666.063 / 657.991 | 136 | 2 / 2 |
| vector_lookup_linear | 218.8931 / 197.9274 | 2188.931 / 1979.274 | 136 | 2 / 2 |
| vector_lookup_area_extrapolate | 458.1465 / 459.6088 | 4581.465 / 4596.088 | 740 | 2 / 2 |
| vector_lookup_na | 1428.0064 / 1360.9566 | 14280.064 / 13609.566 | 384 | 8 / 8 |

`vector_lookup_na` 每次对 16 个元素分别执行 mode 5、6、8、9，checksum 384，读取 8 次。测量后段出现多个未修改场景同步变慢的系统负载现象，因此这里只记录新场景原始结果，不据此宣称相对收益或回退。

每轮两次输入读取分别来自源数组和 offset/x；没有重复读取源定义。ELM MAP 直接读取源值，不复制源数组。普通 VECTOR LOOKUP 每轮只建立一次等距表；多行场景每行建立一次表，因为 y 可以逐行变化。AREA 相对普通 Lookup 的增量来自分段点遍历和面积累加；当前分场景计时与调用计数未发现不必要重复求值，不做无热点证据的改写。

最终 Release 与 Debug 均构建 `all-test-targets`，CTest 各 31/31 通过；`git diff --check` 通过。

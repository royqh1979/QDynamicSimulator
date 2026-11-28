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

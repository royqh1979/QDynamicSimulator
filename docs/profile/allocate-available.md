# ALLOCATE AVAILABLE 验证与 Profile

## 参考验证

核心测试覆盖零/充足/部分供给、同优先级比例分配、输入不变性及非法供给、ptype 和 pwidth。四种连续 profile、零需求、分离供给和混合批维度由 SDXorg `allocate_available` 全模型覆盖。

原模型的维度名 `size` 与当前保留函数名冲突，且 MDL 导入器尚不支持该处命名元素下标。`tests/reference/check_allocate_available.py` 保留原文件，生成 `tests/data/allocate-available.mdl`：只将 size 改为 element_size，并在函数调用处把 ptype 标记改为数字 1。测试仍逐列使用原 Vensim `output.tab`。

运行脚本还会实际执行 PySD 3.14.2，保存 `tests/data/allocate-available-pysd.csv` 和生成的 `tests/data/allocate-available.py`。358 个共享列在 `rtol=0.02, atol=2e-6` 下通过，最大绝对误差为 0.01048371453205732；PySD 文档明确说明优化器结果可能与 Vensim 不同。因此仅该端到端测试使用 2% 相对容差，其它模型容差不变。当前实现与 PySD 使用相同 profile 方程，结果路径已核对。

`ptype+10` 整数分配变体没有足够本地协议依据，当前明确拒绝，不用普通四舍五入冒充。

## Profile

Release 两轮直接运行 `profile-builtins.exe 100000 16`，每轮对 16 个矩形 profile 请求分配总需求的一半：

| 两轮总耗时 ms | 两轮每轮 ns | checksum | input_reads/轮 |
| --- | --- | --- | --- |
| 406.4527 / 406.6083 | 4064.527 / 4066.083 | 68 | 2 / 2 |

每轮只读取一次请求和一次 profile。共同优先级通过单调括号扩张及 80 次二分计算，不需要优化器、历史状态或完整广播副本。结果 checksum 等于供给，当前不进一步优化。

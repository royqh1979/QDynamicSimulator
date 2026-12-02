# Safe Division 标量回退专项分析

## 场景与工具

专项工具：`tests/profile/SafeDivisionProfile.cpp`，目标 `profile-safe-division`。

```bash
profile-safe-division.exe 10000
```

输出场景、迭代数、总耗时、归一化 ns/iteration 和 checksum。包含完整 safe 公式、XIDZ/ZIDZ 零分母与非零分母、普通除法、二元加法和字面量循环基线。

完整 safe 公式与既有 `profile-builtins` 相同：

```text
XIDZ(6, 0, 7) + ZIDZ(6, 0) + XIDZ(6, 3, 7) + ZIDZ(6, 3)
```

基线为独立 worktree 的 `1ceae8e`。候选、NA 检查消融和二元结构消融使用同一工具，每轮 10000 次并交错执行 20 轮。

## 证据与结论

- 初版 `containsMissingValue` 高频非内联调用已在此前阶段移除，不是本次 safe 差异的来源。
- 只删除 NA 检查但保留改变后的二元结构，不能稳定消除差异；二元结构和代码布局会掩盖直接检查结果。
- 嵌套二元实现与无检查版本直接交错对照时，`6/3` 和 `1+2` 的 NA 检查成本约 +12%，说明普通二元路径中的内层检查确实有成本。
- 将检查移到 `leftScalar/rightScalar` 获取后并取消前置标量返回，会让标量也先执行维度推导，差异扩大到约 +34–36%，因此该方案被放弃。
- 最终评审决定：本次 safe profile 期间对二元 `elementwise` 的实验性修改全部撤回，恢复到合并基线；仅保留一元 `elementwise` 的 double-first 结构。二元 safe 实现没有随本次工作改变，不宣称获得新的 safe 性能收益。

非零 XIDZ/ZIDZ 的少量波动不能单独证明 builtin 回退；短轮次 gprof 采样不足，未用于结论。原始输出、消融 worktree 和反汇编保留在 `/r/profile-safe-division/`、`/r/qds-safe-ablation/` 和 `/r/build-qds-safe-ablation/`。

## 最终验证

最终交付物只有一元 `elementwise` 的 double-first 修改和本专项 profile 工具。NA、broadcast 和数组专项测试通过，Release 与 Debug 全量 CTest 均为 23/23。

实施过程见 [Safe Division 标量回退专项分析计划](../history/2026-12-03-safe-division-profile-done.md)。

# LocalReference slot 直连性能实验

创建时间：2026-11-30 19:31:41 +0800

分支：`perf/local-reference-slot`，基于 `429d64b`。

## 目标

保留 MacroParameter/MacroLocal 分类、m_writableLocals 删除和通用 value()，消除 LocalReference 调用时构造 `{slot, kind}` 辅助对象的开销，验证无输出宏约 2% 回退是否来自该路径。

## 设计

- `localIndex()` 恢复为只返回 slot。
- `localReference()` 接受 slot 和用于诊断的 ReferenceNode；Release 只执行 Frame 检查和通用 value()。
- Debug 使用节点已有 Kind 校验参数区/局部区和 Frame 自有范围；Unresolved 引用只检查范围，不额外构造角色对象。
- 不改 ReferenceTargetKind、SimulationCompiler 映射、输出写回、directValue/slotValue 或持久化语义。

## 验收

- TestEvaluation、TestMacros、TestSimulation 专项及 Release 后 Debug 全量回归。
- 与 `429d64b` 同机交替比较无输出、单输出和非 invoke；保留所有轮次，不预设收益。
- 若无稳定改善，撤回；若改善，记录实际差异，不把非 invoke 变化归因于该修改。

## 结果

专项 TestEvaluation 31 项、TestMacros 9 项、TestSimulation 37 项通过。与 `429d64b` 的 5 批、每批 8 轮总体均值：

| 场景 | 原实现 ns/步 | slot 直连 ns/步 | 变化 |
| --- | ---: | ---: | ---: |
| 无输出宏 | 267.208 | 269.812 | +0.97% |
| 单输出宏 | 315.577 | 319.991 | +1.40% |
| 非 invoke | 294.370 | 300.482 | +2.08% |

所有场景均未改善，且非 invoke 也变慢，不能将其它回退归因于 LocalReference 辅助对象。该实验不保留，生产修改撤回，历史标记为放弃。

## 范围修正与最终结果

首次实验错误地同时修改了 localIndex() 和通用 reference()，扩大了范围。随后恢复它们，仅给 LocalReferenceNode 的 localReference() 增加 slot 重载；localIndex()、localValue() 和通用 reference() 保持不变。Debug 使用节点已有 Kind 校验 Frame 范围，Release 只传 slot，不再构造辅助 LocalReference 对象。

严格限定后的 5 批、每批 8 轮均值：

| 场景 | `429d64b` ns/步 | slot 重载 ns/步 | 变化 |
| --- | ---: | ---: | ---: |
| 无输出宏 | 268.986 | 269.457 | +0.18% |
| 单输出宏 | 312.548 | 314.788 | +0.72% |
| 非 invoke | 289.069 | 289.471 | +0.14% |

无输出和非 invoke 基本持平，单输出小幅回退。该结果不支持把此前回退归因于 LocalReference 辅助对象，也不宣称 slot 重载是性能优化；保留它仅是调用路径简化。

补充审计未发现其它应当一并修改的同类临时对象。通用无 Plan 求值的 LocalReference 不在 Simulation Plan 热路径；outputPosition/resolveOutput 的 optional 承担必要缺失语义；ExecutionStack::Mark 虽被读取两次但只是三个整数，没有证据支持继续改接口。

最终 Release 和 Debug 全量 CTest 均 17/17 通过。用户批准提交、合并和推送。

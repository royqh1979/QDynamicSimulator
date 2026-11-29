# 状态函数名称描述重构计划

创建时间：2026-11-29 14:42:58 +0800

分支：`refactor/stateful-function-descriptors`，基于 `e4f2707`。当前处于设计复审，尚未修改生产代码；不自动合并或推送。

## 1. 实际问题

`Simulation.cpp` 在支持检查、CachedValue 分类和 Delay 绑定中分别使用多组 `nameKey ==`。需要消除的是重复的名称识别与可能不一致的分类，不是把所有编译参数集中到一个对象。

## 2. 已否决的初版方案

初版曾设计一张包含协议、CachedValueKind、DelayKind、默认阶数和 generic 的总表。该方案混淆名称分类与 Delay 专有编译参数，形成过度集中的配置表，已按评审意见撤回，不作为实施目标。

Delay 阶数和 generic 不应由通用状态函数表查询；它们只属于 Delay 编译协议。

## 3. 待审核的窄化方案

按现有两个独立协议分别提供查询，不建立总表：

```text
CachedValue：nameKey -> CachedValueKind
Delay：nameKey -> Delay 自有描述（DelayKind、默认阶数、generic）
```

- `supportedCall()` 分别询问两类协议是否存在，避免维护第三份“全部状态函数名称”列表。
- CachedValue 编译只读取 CachedValueKind；Delay 编译只读取 Delay 自有描述。
- FunctionSignature 继续独立负责参数个数；placement 规则和诊断保持原样。
- 不新增通用字段来容纳另一类协议，不引入同时含大量无效字段的联合描述。
- 描述只在编译期使用，不进入 Plan 或 Run；节点、状态、诊断和数值语义均不变。

该方案仍需审核后实施。若只需消除 CachedValue 的名称判断，也可以进一步缩小为仅建立 CachedValue 映射，Delay 保持现有实现；选择依据应是实际重复和维护风险，而不是为了查表而查表。

## 4. 支持性预检职责审查

进一步审查发现，`supportedCall()` 本身已混合多种职责：用 FunctionSignature 区分已知内置函数与待解析 Macro/Lookup、按类别和名称判断模拟器支持性，并由 `scanSupportedCalls()` 递归检查宏体；之后 `SimulationCompiler::call()` 又重复状态识别和实际绑定。因此，让它分别查询 CachedValue 和 Delay 只是在延续职责混杂，不是合理目标。

待审核的根本方向是删除独立的支持性预检，让绑定成为唯一支持性判断，并由绑定失败产生 unsupported 诊断；SELF 同样交由引用绑定处理。实施前必须核对宏递归、未使用宏、错误代码、SourceSpan 和诊断顺序，不能用删除重复为名改变这些语义。

## 5. 验证边界

若实施，保持全部 Delay/SMOOTH 别名、INITIAL/INIT、SAMPLE IF TRUE、PREVIOUS、REINITIAL、未支持函数和 placement 诊断不变；执行专项测试、编译/运行 profile 及 Release 后 Debug 全量回归。性能用于发现新增哈希、分配或运行期回退，不预设结构重构必然提速。

## 6. 非目标

- 不实现新函数，不支持 SELF、带状态宏或其它新状态协议。
- 不用一张表统一管理 Delay 阶数、generic 和 CachedValue 分类。
- 不合并 FunctionSignature，不改公开 API、文件格式或运行期状态。

## 放弃结论

继续审计发现运行期 Evaluation 仍有 64 处 `nameKey ==`，编译器多个 AST 遍历也绕过 FormulaNodeKind 使用 dynamic_cast 链。问题已超出状态函数名称表，任何局部表方案都会留下重复分派。本计划未修改生产代码，至此放弃；后续整体方案见 `2026-11-29-function-dispatch-done.md`。

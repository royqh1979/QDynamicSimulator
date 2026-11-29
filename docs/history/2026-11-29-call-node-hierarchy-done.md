# 调用节点体系重构方案

创建时间：2026-11-29 11:28:57 +0800

建议分支：`refactor/call-node-hierarchy`。当前 `feature/sample-if-true` 中有未提交的 SAMPLE 局部修改，正式实施时先审查并清理，不把它们当作既定设计保留。重构期间不合并、不推送；复用标准 Release/Debug 构建目录。

## 1. 目标与原则

目标不是增加类数量，而是让公共调用信息复用、各类协议高内聚、类型之间低耦合：

- 不为每个函数创建 NodeType，只为确实不同的调用/状态协议建立类型；
- BoundCallNode 只负责所有调用共有的 nameKey、arguments、SourceSpan；
- 各派生节点只保存自身绑定信息，不再保存无效字段组合；
- BoundCallKind 最终删除，FormulaNodeKind 与具体节点类型负责分派；
- 不为未来函数创建空壳类型，不为 SAMPLE IF TRUE 单独创建 SampleIfTrueNode。

## 2. 目标类型体系

```text
FormulaNode
└─ BoundCallNode（抽象）
   ├─ BuiltinCallNode         FunctionSignature
   ├─ MacroCallNode           CompiledMacroDefinition*
   ├─ LookupCallNode          LookupDefinition*
   ├─ DelayNode               DelayPlan 下标
   ├─ CachedValueNode         CachedValueKind + 缓存槽下标
   ├─ IntegratedStateNode     后续显式积分协议
   ├─ ArrayShiftNode          后续数组副作用协议
   └─ ActiveInitialNode       后续初始化专用协议
```

约束：

- BoundCallNode 不保存 Macro/Lookup/Delay/CachedValue 专用字段，不设置 BoundCallKind；
- MacroCallNode 只引用 Plan 自持有的编译宏及其 AST、默认参数和局部槽；
- LookupCallNode 只引用配套不可变 Document 副本中的 LookupDefinition；
- DelayNode 只引用真正的历史/延迟状态，DelayPlan 继续负责 Fixed/Material/Information；
- CachedValueNode 只引用轻量缓存，kind 为 Initial/Reinitial/SampleIfTrue/Previous；
- RANDOM 等使用 RandomStreamState，继续使用 BuiltinCallNode；
- InitialNode 和 DelayKind::Initial 在迁移后删除，不保留兼容平行类型。

## 3. 状态计划边界

- DelayPlan/DelayState：历史槽、级联、速率和 Euler/RK4 推进，只服务 Delay。
- CachedValuePlan/CachedValueState：value、initialized 和数组布局，不保存 delayTime、速率或历史序列。
- CachedValue 的 advance 规则分别处理：INITIAL 初始化后只读；SAMPLE 按条件更新；PREVIOUS 按完整 DT 推进；REINITIAL 只在将来的 resumed run 中重新计算。
- 带状态宏继续拒绝，宏调用路径状态身份不得复用普通调用点槽位。

## 4. 分阶段实施

### 阶段 A：基线与清理

- 审查当前未提交 SAMPLE 局部修改，移除未确认的 SampleIfTrueNode/BoundCallKind 扩展；
- 运行现有 Release 全量和 profile，固定 Delay、INITIAL、随机、宏、数组及 XMILE 基线；
- 明确所有 raw pointer 的 Plan/Document 生命周期与 SourceSpan 不变量。

### 阶段 B：普通调用节点拆分

- 将 BoundCallNode 改为公共抽象基类；
- 实现 BuiltinCallNode、MacroCallNode、LookupCallNode；
- 保持普通内置函数、宏默认参数/递归、Lookup 求值和数组广播不变；
- 运行普通调用专项和全量回归。

### 阶段 C：DelayNode 迁移

- Delay 调用从 BoundCallNode 迁到 DelayNode，删除 BoundCallKind::Delay；
- DelayPlan 不再承担 CachedValue，保持 DELAY/SMOOTH 的解析解、数组、Euler/RK4、可变延迟和 XMILE 输出；
- 删除旧 Binding 分支，不保留双路径。

### 阶段 D：CachedValue 与 INITIAL 迁移

- INITIAL 从 InitialNode/DelayKind::Initial 迁到 CachedValueNode；
- 独立 CachedValuePlan/CachedValueState，保留条件短路预初始化、数组元素、随机初值和独立 Run 生命周期；
- 保持现有 INITIAL/INIT 全部测试通过后，再实现新函数。

### 阶段 E：SAMPLE IF TRUE

- 强制整个右端公式，条件为真时更新采样，条件为假时保持；
- 初始值只在尚无采样且条件为假时使用，RK 中间阶段允许变化，输出按完整时间步记录；
- 使用 SDXorg/PySD 同模型逐时刻输出、数组、初始化真假、非法嵌套和带状态宏测试。

### 阶段 F：PREVIOUS 与 REINITIAL

- PREVIOUS 第一参数按 XMILE 为变量，第二参数为初始值表达式；每个完整 DT 推进一次，RK 中间阶段不推进；
- REINITIAL 复用 INITIAL 协议，当前无 resumed run 差异；
- SAMPLE 使用 SDXorg/PySD 同模型参考；PySD 未实现 PREVIOUS/REINITIAL 时按用户确认使用 XMILE/Vensim 协议黄金结果，不伪造外部参考；三者均提供单元测试和独立 profile。

## 5. 验收与性能边界

- 普通调用、宏递归/默认参数、Lookup、Delay 解析解和数组、INITIAL 条件短路、随机序列、XMILE corpus 全部保持；
- SAMPLE 必须有 PySD 同模型结果；PREVIOUS/REINITIAL 因 PySD 未实现而使用明确注明协议来源的黄金结果，不声称经过外部工具验证；
- profile 记录编译/运行耗时、节点数、分配、checksum 和归一化耗时，检查重复求值、分配、拷贝和不必要遍历；
- 分别复测安全除法、Delay 和普通仿真，确认新增类型没有热路径回退；
- Release 后 Debug 全量通过，保留环境失败说明；
- 完成后更新当前设计、NEWS、history 和 profile，按授权提交，不合并、不推送。

## 6. 非目标

- 不实现 SHIFT IF TRUE、ACTIVE INITIAL、INTEG/FORCST/TREND、TIME SHIFT、QUEUE/CONVEYOR；
- 不改变 Value/ArrayValue 表示、RandomStreamState、ExecutionStack 固定存储或 Canonical 数组布局；
- 不通过兼容层同时保留旧 BoundCallKind 和新节点类型；
- 不为减少类数量而重新合并状态协议。

## 完成结论

阶段 A–F 均已完成。普通调用、Delay 和 CachedValue 不再共享无效字段组合；BoundCallKind、InitialNode 和 DelayKind::Initial 已删除。SAMPLE IF TRUE、PREVIOUS、REINITIAL 与 INITIAL 共用轻量状态存储，但各自保持独立更新协议，没有新增 Delay 或宏状态平行模型。

PREVIOUS 整步推进通过统一 selectState 恢复完整 DT 工作区，避免 RK 阶段指针失效；SAMPLE 单值返回移除了不必要的 QVector 分配。完整测试和 profile 结果见 [CachedValue 函数协议与实施记录](2026-11-29-cached-value-functions-done.md)及 [内置函数验证与 Profile](../profile/builtin-functions.md)。

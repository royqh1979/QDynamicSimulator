# 公式节点与函数分派体系重构计划

创建时间：2026-11-29 14:53:23 +0800；本版按正交性评审重新设计。

状态：已完成。状态函数总表、FunctionCategory、把 FormulaNodeKind/Unsupported 放入 FunctionSignature 等中间方案均在评审中否决；中断改动已清理到已提交基线后再实施本设计。

## 1. 从编辑器需求出发

公式系统实际需要五类能力：

1. Parser 保存表达式结构、名称和 SourceSpan；
2. Analysis 解析引用/调用对象、检查 arity、建立依赖并诊断；
3. Compiler 将源 AST 转为 Plan 自持有的绑定 AST；
4. Evaluator 按具体操作和状态协议执行；
5. 编辑器只使用名称、签名、诊断和结果，不关心 AST 节点类型。

因此 Kind 必须按这些不同维度划分，不能用一个枚举同时回答所有问题。

## 2. 正交 Kind 体系

### 2.1 FormulaNodeKind：只表示表达式结构

```text
Number
Reference
Unary
Binary
Call
Conditional
Subscript
Wildcard
Range
DimensionPosition
ArrayLiteral
```

它只回答“这个表达式的结构是什么”。删除 BoundReference、LocalReference、BuiltinCall、MacroCall、LookupCall、Delay、CachedValue 等绑定/函数语义值，不增加 Unsupported。

所有节点仍有唯一 `kind + SourceSpan`；源节点和绑定节点不再通过两套 FormulaNodeKind 值区分。

### 2.2 ReferenceTargetKind：只表示引用解析到哪里

```text
Unresolved              原始 Reference
ModelVariable           EntityId
Dimension               当前维度元素
DimensionElement        固定维度元素序号
MacroParameter          编译期栈槽
Time / Dt / StartTime / StopTime
Pi / Infinity
Self                    仅在协议允许时
```

Reference 节点统一具有 target kind；Unresolved 不需要 EntityId/槽位，绑定后按 target kind 读取对应字段。MacroParameter 不再靠 FormulaNodeKind::LocalReference 与引用结构混分。

### 2.3 CallTargetKind：只表示调用解析到哪里

```text
Unresolved              原始 Call
Builtin                 FunctionId + 对应执行信息
Macro                   Plan 内 CompiledMacroDefinition
Lookup                  不可变 Document 副本内 LookupDefinition
```

Call 节点统一具有 target kind。Delay 和 CachedValue 不是 CallTargetKind，因为它们仍然是 Builtin；状态协议由下一维度表达。

### 2.4 FunctionId：只表示具体内置操作

例如 Abs、Sin、Random、Initial、Previous、Delay1、Smooth3。别名可共享 FunctionId，同时保留各自 nameKey 和 arity。它只回答“执行什么操作”，不回答调用对象、节点结构或支持性。

### 2.5 FunctionStateKind：只表示执行状态协议

```text
None                    无状态纯函数
CachedValue             轻量缓存值
Delay                   历史/级联延迟状态
IntegratedState         显式积分/预测状态语义，当前可标记但未实现
```

它只回答“执行需要什么状态协议”。所有内置函数都有该属性，注册表可直接提供。Compiler 据此选择普通 Builtin、CachedValue 或 Delay 绑定路径；Delay 阶数/generic、CachedValueKind 等仍属于各自协议，不进入公共字段。

后续协议只有实际语义需要时才扩展；Kind 值不是空壳节点，也不暗示已支持。

### 2.6 支持性不是 Kind

`Unsupported` 不属于以上任何枚举。注册项使用独立 `simulationSupported` 布尔属性表达当前模拟器能力。它所有内置函数都有且可直接查表得到，但不会与状态协议或节点类型混淆。

通用原始 AST 求值与仿真绑定是不同上下文；通用求值仅接受已实现的无状态内置调用，原始状态函数继续明确拒绝。SELF 的通用引用求值与仿真支持分别处理。

## 3. FunctionSignature 的字段边界

注册表值仍暂名 FunctionSignature，包含且仅包含所有内置函数共有、查表直接得到并被实际消费的信息：

```text
minArguments
maxArguments
FunctionId id
FunctionStateKind stateKind
bool simulationSupported
```

不包含：

- FunctionCategory：与 FunctionId/StateKind 重复；
- FormulaNodeKind：所有函数调用的结构都只是 Call；
- CallTargetKind：表内对象已经都是 Builtin；
- CachedValueKind、DelayKind、Delay 阶数/generic：专有协议字段；
- 随机流参数位置、placement 规则：具体操作或校验规则，由 FunctionId 对应的实现管理。

如果后续认为“Signature”名称已不能覆盖 stateKind/support，可再将注册项改名 BuiltinFunctionDefinition，并把纯 arity 签名嵌套其中；命名调整不改变上述正交边界。

## 4. Node 信息充分性

- 原始 Number/Reference/Call 等只保存源结构、nameKey、参数和 SourceSpan；语义解析留给 Analysis/Compiler，不在 Parser 中查 Document。
- 绑定 Reference 必须保存 ReferenceTargetKind 及对应 EntityId/元素序号/宏槽位。
- 绑定 Call 必须保存 CallTargetKind；Builtin 还保存 FunctionId、FunctionStateKind 和执行所需信息。
- DelayNode 通过 state 下标取得 DelayPlan，运行期不需要 FunctionId；CachedValueNode 通过 CachedValueKind + state 下标执行，也不需要重复 FunctionId。
- Macro/Lookup 的非拥有指针寿命继续由 Request 的 Plan/Document 共同所有权保证。
- 节点所有权仍使用 unique_ptr；Kind 重构不改变 Document/Plan/Run 所有权。

## 5. Analysis 与 Compiler 边界

`analyzeDocument()` 当前负责通用名称/arity 检查、Macro 传递依赖、依赖图、代数环和未使用变量，但 Compiler 又重复解析名称和调用。

推荐由 SimulationCompiler 在一次绑定中直接生成初始化/运行期仿真依赖，不再调用 analyzeDocument；通用 Analysis 继续服务编辑器校验，Causes 后续读取 Plan 依赖。双方共享 Document 注册表和内置函数注册项，不在 AnalysisReport 增加 AST 指针注解。

`scanSupportedCalls()` 的独立支持性预检应随绑定依赖建立而消除或缩减；必须保持未使用宏、已调用宏、错误码、SourceSpan 和诊断顺序的明确语义。

## 6. 实施步骤（审核后）

1. 清理中断改动，固定现有别名、诊断、数值和 profile 基线。
2. 先实现正交 Kind 和注册项，不改变求值语义；覆盖类型/字段不变量测试。
3. 迁移 Reference/Call 绑定与 Evaluator，删除字符串二次分派和 FunctionCategory。
4. 将 AST 遍历改为 FormulaNodeKind 结构分派；Reference/Call 内再按各自 target kind 分派，删除 dynamic_cast 失败链。
5. 让 Compiler 在绑定中生成仿真依赖，移除重复支持性预检和 analyzeDocument 依赖，迁移 Causes。
6. 每阶段专项测试和 profile；最终 Release 后 Debug 全量回归，XMILE corpus 开启。

## 7. 不变量与验收

- 数值结果、随机序列、采样时点、Euler/RK4、错误/取消、诊断和文件格式不变。
- 不实现新函数，不借 IntegratedState 等枚举声称支持新语义。
- 不用一个 Kind 同时表达结构、调用对象、状态协议和支持性；不在节点和注册项中重复保存相互可不一致的分类。
- 复用 `profile-simulation 1000`、`profile-builtins 1000000 16/4` 和 Delay profile，比较编译/运行总耗时、归一化耗时、checksum、名称查询和分配；稳定回退必须解释。

## 8. 实际结果

- FunctionSignature 最终只含 arity、FunctionId、FunctionStateKind 和 simulationSupported；FunctionCategory 删除。
- FormulaNodeKind 只保留结构节点；ReferenceTargetKind/CallTargetKind 分别负责引用与调用绑定，FunctionStateKind 负责状态协议。CachedValueNode 的专有访问改名为 cachedValueKind，避免遮蔽 FormulaNode::kind。
- Evaluation、Analysis、Simulation 编译和节点计数中的 Node dynamic_cast 失败链均移除；内置函数执行不再比较 nameKey。
- Compiler 在绑定时收集直接引用、宏体、嵌套宏和实际默认参数依赖，Plan 保存引用表供拓扑与 Causes 使用；compileSimulation 不再调用 analyzeDocument。测试逐元素比较 Plan 与通用 Analysis 的引用集合。
- 支持性预检为保留宏递归、未使用宏和诊断顺序而保留，但与绑定只读同一个 simulationSupported 字段，不再有独立支持名单。
- 新遍历覆盖函数参数子树，修复了旧实现漏检 `ABS(sample_if_true(...))` 和 `ABS(delayn(...))` 的 placement 问题，并加入回归。
- 两轮 Release profile 的主要收益、SAMPLE 小幅波动和 Delay 分配见 `docs/profile/function-dispatch.md`。
- Debug 18/18 CTest 通过。Release 17/18 通过；editor-commands 仅因 Windows 系统剪贴板被占用的 OleSetClipboard 错误失败，三次重试相同，其它测试通过。按既有决定不处理该系统问题。

# 统一名称管理、宏展开与绑定 AST 设计

## 1. 目标与边界

Document 统一管理名称占用、对象定位和 invokable 定义。每次仿真仍在独立 Document 副本上编译，源 Document 及原始 AST 完全不变。宏只在编译期静态展开；SimulationPlan 自持有展开执行模型和完整绑定 AST，运行期不再按 nameKey 查询全局引用、宏或函数。

不使用 Plan revision、Plan 缓存、跨 Run Plan 复用或 Document 内的 `name+actualArgumentCount` 派生表。名称绑定重构见 [Document 名称管理与 Plan 绑定 AST 重构计划](../history/2026-11-28-call-resolution-done.md)，宏静态展开见 [宏编译期静态展开重构计划](../history/2026-11-30-static-macro-expansion-done.md)。

## 2. Document 名称管理

Document 自己承担 registry 职责，不增加独立 registry 对象或只为统一名称访问而增加多态基类。ModelElement、Dimension、MacroDefinition 各自保留具体 `displayName()`/`nameKey()` 接口：displayName 用于展示和持久化，nameKey 用于索引与语义解析。

逻辑上区分两类索引：

1. **Invokable 定义按 nameKey 聚类**
   - Builtin 来自进程级静态函数签名表，不由 Document 拥有；
   - Macro 使用 MacroSignature 有序容器保存重载，支持按 name 取得同名范围；
   - 独立 Lookup 使用 EntityId 定位，固定接受一个参数；
   - 带内联 Lookup 的 Variable/Flow 不因此成为独立 invokable。
2. **其它命名对象**
   - Stock、Flow、普通 Variable 使用 `nameKey -> EntityId`；
   - Dimension 使用 `nameKey -> Dimension 下标`；
   - Dimension 当前只可追加，下标在 Document 内容不变时稳定；未来删除、改名或重排必须由 Document 同步维护。

索引只保存类型和定位值，不保存长期对象指针。Lookup 只登记在 invokable 侧；`Document::findByName()` 等门面隐藏索引分布，调用方不自行组合多张表。

名称规则：

- 创建、恢复、改名和名称生成检查全部名称类别；任意 Macro 重载占用名称即拒绝其它同名对象。
- Builtin 名称不能被 Macro、Lookup 或普通对象覆盖。
- 定义 Macro 时按 name 取得重载集合，以正式形参总数、必需参数个数和输出个数检查重复及默认值范围重叠。
- 纯 name 查询用于命名冲突及区分“函数不存在”和“名称存在但没有匹配参数个数”。
- 普通裸引用不调用零参数 Macro；宏参数和 DimensionElement 遵守局部/所属作用域，不进入 Document 全局名称表。
- 创建、恢复、改名、删除、宏新增首个重载、clear 和移动必须保持对象容器与两类索引一致；宏新增其它重载及 `setMacro()` 不改变名称绑定。

`findByName()`、`findDimension()`、`findMacro()` 等多态查询仍返回仅限当前同步调用栈使用的 const 指针；Document 修改、移动、清空或销毁后重新查询。

## 3. 源 Document 与 ExpandedModel

源 Document 是宏定义、源公式、SourceSpan 和持久化的唯一权威。`MacroExpander` 每次编译生成独立的 `ExpandedModel`，不写回源 Document：

- 原始变量保留原 EntityId、nameKey、displayName、kind、unit、Dimension、Lookup 和 FlowEndpoints；生成变量使用不与原 ID 冲突的新 EntityId。
- 每次宏调用按静态调用树生成独立的参数、主返回、内部变量和输出实例，名称采用 `#编号>名称#` 形式。
- 每个实参或实际使用的默认参数生成独立变量，保证实参只求值一次；宏内引用替换为对应展开变量引用，不做文本替换。默认参数按声明顺序展开，只能引用前序参数；全部参数处理完后才登记宏方程，避免默认参数捕获主返回或内部变量。
- ExpandedVariable 不保存 caller dimensions、evaluationDimensions、assignmentDimensions 或 evaluationOwner。原始目标的声明维度由 compileSimulation 直接从 Document 写入 Plan；所有普通/展开公式整体求值为自身 Value，标量广播、列表绑定和目标校验只在实际 assignment 中执行。
- 输出生产者仍按原公式只求值一次，调用方目标或 caller 的展开局部目标保存对该生产者的引用，不复制生产者 AST、source 或解析 issues；重复生产、重复写入及非法目标在展开期诊断。
- 直接和间接自递归在展开期以 `recursive-macro` 拒绝，不进入运行时。
- 宏内 INTEG、DELAY、SMOOTH、INITIAL 等调用保留为普通展开公式，后续复用与宏外相同的状态协议；每个静态调用实例和数组元素因此拥有独立状态。

ExpandedModel 是 Plan 私有的不可变执行表示，不是第二套可编辑 Document，也不保存 MacroDefinition 或 MacroCallNode。其 ID/nameKey 查找表使用整数 vector 下标；追加变量时只增量 insert 新项，不在每次追加后全量 reindex。vector 扩容不改变下标有效性。

仿真编译在字面展开后、StateSlot 和状态布局前执行独立 ExpandedFormulaOptimizer。它对编译器生成的完整 Reference 公式做 DAG 复制传播，并可内联全部 AST 中仅引用一次、位于必然求值位置且无随机/时间/状态副作用的纯公式；多引用、惰性位置和无法证明安全的公式保留。原始 Variable、Stock、Flow 和实际状态调用保留。优化后 Plan 不承诺提供被删除 `#...` 变量的历史。通用 `expandSimulationModel()` 不执行该优化，仍返回完整字面展开并保持外部 reader 求值次数。

## 4. SimulationPlan 的所有权

```text
SimulationRunRequest
└─ SimulationPlan plan（仅可移动）
    ├─ ExpandedModel
    │   ├─ 展开变量、Formula/AST、Dimension 和 LookupDefinition
    │   └─ 原始 FlowEndpoints 与源变量身份
    ├─ Variable/Flow/Stock 初值和逐元素 CompiledFormula
    ├─ 初始化/运行期执行顺序、ArrayLayout 和 Stock/Flow 关系
    ├─ Delay/CachedValue/IntegratedState 计划
    ├─ 执行依赖与原始变量源级 Causes
    └─ simulationRevision 和其它不可变执行信息
```

UI 每次运行仍通过现有 QDS 内存通道创建 Document 副本并完成编译，但副本不进入 Request。Runner 只接收 Plan；Run 只保存不可变结果和元数据，不持有 Document、Plan 或 AST 指针。

CompiledFormula 保存其内部 CachedValueNode 的 Initial/Previous const 指针列表，分别供初始化补齐和完整 DT 推进。节点由 CompiledFormula 自持有的 unique_ptr 独立分配，移动 Plan 不改变节点地址。LookupCallNode 的 const 指针只指向同一 Plan 的 ExpandedModel 内 LookupDefinition；Plan 发布后不可变，移动 vector 不改变其堆缓冲区地址。上述内部指针均不进入历史 SimulationRun。

## 5. 绑定节点与编译阶段

显式 Bound 节点位于 `core/formula/Binding.h`：

- 所有 Reference 的 FormulaNodeKind 都是 Reference；BoundReferenceNode 绑定全局变量 StateSlot、Dimension、DimensionElement、TIME/DT/STARTTIME/STOPTIME/PI/INF 等语义。宏参数和宏局部不再拥有单独 ReferenceTargetKind。
- 所有 Call 的 FormulaNodeKind 都是 Call；CallTargetKind 只区分 Unresolved/Builtin/Lookup，FunctionStateKind 独立表示 None/Delay/CachedValue/IntegratedState。
- BuiltinCallNode 保存 FunctionSignature；LookupCallNode 指向 Plan 内 LookupDefinition；DelayNode、CachedValueNode 和 IntegratedStateNode 分别保存自己的状态计划下标。
- BoundOutputTarget 只用于内建 DELAYP 的模型变量 StateSlot。宏输出在展开阶段已经成为目标变量公式，不再经过运行时输出引用栈。

编译分四个明确阶段：

1. **静态展开**：生成 ExpandedModel 和展开 AST，只处理源码语义、参数、输出和静态实例身份。
2. **公式优化**：在布局前复制传播生成别名，内联单用纯公式并删除失效公式；不处理多引用、惰性位置或状态调用。
3. **变量及状态布局**：统一分配 StateSlot、ArrayLayout 和 Delay/CachedValue/IntegratedState 状态区，建立初始化/运行期依赖和执行顺序。
4. **AST 绑定与执行**：把展开 AST 中的变量引用绑定为 StateSlot。裸地址只属于具体 Run 和 RK 阶段，不写入共享 AST。

执行拓扑只使用展开依赖。原始宏调用的 Causes 使用独立保存的源级传递依赖，不把内部展开节点冒充源模型原因；普通公式继续使用编译器的初始化/运行期分阶段依赖。`analyzeDocument()` 只提供这份源级元数据，不参与执行拓扑构建。

未知变量、未知函数、无匹配重载和错误参数个数在编译阶段诊断。`name + actualArgumentCount` 只用于展开时的调用选择，不形成 Document 或运行期查表结构。

## 6. Runner 与通用求值

- SimulationRunner 从 Plan 获取绑定 AST 和展开变量元数据，不再从 Document 获取原始公式。
- 全局引用按 StateSlot 读取当前阶段的连续状态表；执行热路径不按 EntityId/nameKey 查询。
- 展开参数变量进入同一依赖 DAG，实参和默认参数只求值一次；宏主返回、内部变量和输出与普通变量使用同一求值器。
- ExecutionStack 只保存内置函数的直接 Value 参数和 entrySP；ValueArena 只保存固定全局状态区。宏 Frame、LocalReference、ValueSlot、输出引用和递归深度限制已删除。
- 通用无编译 `evaluateFormula()` 继续接受原始或展开 AST 及现有 readers，用于非仿真公式求值；它不再提供 MacroReader。需要求值含宏的 Document 公式时，先展开，再以同一 evaluateFormula 求值展开 AST，测试辅助通道集中实现这一顺序。
- 当前编辑 Document 的后续修改不影响 Worker；Request 的 Plan 所有权覆盖整个执行期间。Run 的 modelRevision 使用 Plan 保存的源 simulationRevision 判断过期。

## 7. 验证与 profile

- 名称冲突、宏重载/默认参数、Lookup、中文名称、改名、删除/恢复、clear 和移动后索引一致。
- 原始 Document、公式文本、AST、SourceSpan 和原始 EntityId 在编译前后不变；Plan 移动后内部绑定仍有效。
- 纯宏、前参默认值、实参单次求值、内部变量、多个输出、嵌套输出及重复写入诊断。
- 同一宏多个调用点、嵌套调用树、IF 和数组元素的状态独立；INITIAL、SAMPLE IF TRUE、DELAY、VSMOOTH 及 Euler/RK4 数值一致。
- 直接/间接递归均以 `recursive-macro` 拒绝；无宏公式、Lookup、Stock/Flow、数组、错误和取消行为不回退。
- PySD 参考模型、脚本和 CSV 保存在 `tests/data/` 与 `tests/reference/`；PySD 不支持的场景明确记录，不伪造外部验证。
- `profile-formula` 分别记录 analysis、静态展开和展开后求值；`profile-output-parameters` 对比展开宏与等价直接公式；`profile-integrated-state` 对比状态宏与等价直接 INTEG。编译耗时、运行耗时、分配和 checksum 分开审查。

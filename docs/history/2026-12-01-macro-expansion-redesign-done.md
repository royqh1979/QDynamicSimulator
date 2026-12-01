# 宏展开语义重新审计与设计

创建时间：2026-12-01 13:52:48 +0800

分支：`refactor/literal-macro-expansion`。

状态：**已完成。**本计划取代已放弃的 `2026-12-01-macro-value-bindings-abandon.md`。

## 1. 目标不变量

完全展开后的模型必须满足：

1. 不再有 Macro、MacroCall、参数作用域或“属于哪个 caller”的运行时概念。
2. 展开变量与普通变量使用相同的 Formula、Value、EvaluationContext、assignment、状态和历史协议。
3. 变量不保存其它变量的 dimensions、ArrayLayout 或 evaluationOwner；ArrayValue 形成后自行携带 dimensions/shape。
4. 表达式按自身语义求值，只有运算和 assignment 按操作数/目标声明执行维度匹配、广播、列表绑定和校验。
5. 实参在规定求值点只求值一次；默认参数、IF、随机、状态、输出和嵌套调用语义不变。
6. ArrayLayout 只是 Plan 的执行信息，不是宏语义；内联是后续独立优化，不影响上述规则。

名称唯一化只解决命名冲突。Dimension 当前位置、@n、SELF 和数组列表仍需分别定义，不得用名称唯一性掩盖。

## 2. 当前实现审计

`MacroExpander` 当前执行：

1. 原始变量复制为 ExpandedVariable。
2. 每次调用生成唯一 `#编号>名称` 的参数、主返回和内部变量。
3. 将 caller `context.dimensions` 同时作为所有生成变量的 evaluationDimensions 和 assignmentDimensions。
4. 实参成为参数变量公式，宏内引用改为生成变量引用。
5. 输出目标引用唯一生产者，主返回替换宏调用。
6. 所有变量进入统一初始化和运行期拓扑队列。

这种全局拉平消除了名称作用域，但把调用目标布局直接当作生成变量语义：

- `Identity(N)` 中 #x[N]=N 可以形成正确位置数组；
- `Total(2)` 中 #x[N]=2 却错误预广播，SUM 从 2 变成 6；
- 参数取消 assignmentDimensions 只修复了后者的一部分，主返回/内部变量仍携带目标；
- owner、ScopedFormula 等方案只是在恢复调用上下文，没有让展开公式自身自洽。

Vensim 文档 `mdl-format.md:340-363` 中，`#diddle>SMOOTH#[house]` 的 house 可由状态输入 `tadum[house]` 推导，不需要把 LHS diddle[house] 直接复制给参数。文档 `:256` 还明确宏形参定义不能带下标，调用实参可以是 subscripted values。

## 3. 目标：普通变量 + 独立数组形状分析

### 3.1 ExpandedModel 只保存语义

ExpandedVariable 只保留 ID/nameKey、displayName、kind、公式、原始元数据和状态关系。删除 evaluationDimensions 和 assignmentDimensions，不增加替代身份字段。

原变量的声明维度仍是 Document 的目标声明。展开变量的形状由自己的公式决定。所有变量仍使用普通 Value 和普通 EvaluationContext。

### 3.2 在编译阶段单独分析形状

在展开完成后、StateSlot/状态布局和最终 AST 绑定前，增加统一的数组形状分析。它不是 MacroExpander 的隐式广播，而是所有普通变量共享的编译分析：

- 原始变量：Document 声明形状是 assignment 的权威；公式结果必须与之兼容。
- 展开变量：根据公式及引用形状得到自己的逻辑形状。
- Plan：保存各变量自己的逻辑 ArrayLayout，供 EvaluationScope、状态槽和 assignment 使用。
- ArrayValue：仍携带实际 dimensions/shape；运算和写入不依赖另一套物理模式。

这样 #x=N 的形状为 N，#x=2 的形状为标量，SUM(#x) 的形状为标量，VSMOOTH 主状态的形状来自其 input。结果写入 result[N] 时才按 N 广播或校验。

这不是唯一可能的实现。另一种方向是完全动态 Value：编译期不分析形状，求值后由 ArrayValue 携带维度，状态也动态分配。它不改变变量个数、变量依赖 DAG、ValueArena 的每变量槽位或 Run 历史容器；这些仍由展开结构和 Value 类型统一处理。真正需要重新设计的是每元素 INITIAL/PREVIOUS/DELAY/INTEG 状态槽、目标数组写入和形状变化规则，而不是 ValueArena。静态分析与当前逐元素状态计划更匹配，但仍须用原型和 profile 验证；它不是宏语义的一部分，也不是必须保存到 ExpandedVariable 的字段。

### 3.3 初步形状规则

| 表达式 | 逻辑形状 |
| --- | --- |
| Number、TIME、DT、PI、Dimension.Element | 标量 |
| 普通变量引用 | 被引用变量自己的形状 |
| 裸 Dimension | 该维度当前位置网格；形状含相应 Dimension |
| 一元普通运算 | 操作数形状 |
| 转置 | 反转维度顺序 |
| 二元普通运算 | 全标量则标量；否则使用数组操作数并检查其它数组兼容 |
| 标量条件 IF | 分支形状；数组分支仍需兼容 |
| 数组条件 IF | 条件形状，分支按该形状广播/校验 |
| 固定标量下标 | 删除对应维度，全部固定则标量 |
| 通配/区间/当前位置下标 | 保留所选维度 |
| SUM/MEAN/STDDEV/SIZE/RANK、单参数数组 MAX/MIN | 标量 |
| 普通数学、时间、随机、双参数 MAX/MIN、安全除法 | 全标量则标量，否则使用数组实参形状并检查兼容 |
| INTEG/DELAY/SMOOTH/INITIAL/PREVIOUS/SAMPLE IF TRUE | 主输入实参形状 |
| Lookup | 输入实参形状 |

数组间维度集合不同或形状不兼容仍明确报错。规则应由统一分析器和现有函数签名协作，不能在宏展开器中再复制一套函数名判断。

### 3.4 调用位置相关语法

- **SELF**：实参中的 SELF 在展开时绑定到 caller 原变量；宏方程中的 SELF 按普通生成方程的当前变量处理。需要保存的是名称/EntityId 绑定，不是布局。
- **@n**：实参中的 @n 可在展开时解析为 caller 公式对应 Dimension；生成方程中的 @n 按该生成变量自己的逻辑形状解释。若形状分析存在循环，应给出诊断，不用 caller 布局强行打断。
- **裸 Dimension**：按普通当前位置表达式处理；整体求值可形成位置网格，逐元素求值返回当前位置标量。
- **逗号数组列表**：普通目标在 assignment 时绑定声明形状。把没有维度标签的列表直接作为宏实参需要单独定义“匿名列表 Value”或明确诊断；不得再偷偷使用 LHS 形状补齐。这是唯一尚需参考验证的数组入口，实施前不得自行发明语义。

这些规则完成后，运行期不存在宏专用上下文。

## 4. 各宏特性的展开规则

### 参数与默认参数

- 显式实参仍生成普通参数变量，保证只求值一次；参数形状由实参公式决定。
- 默认参数按顺序展开，可引用前序参数；形状沿普通引用传播。
- 多次引用、IF、随机和状态表达式继续共享同一 StateSlot，不做文本替换或重复执行。

### 主返回与内部方程

- 主返回和内部方程仍是普通生成变量，参与同一依赖 DAG。
- 主公式自引用绑定当前生成主变量，例如 VSMOOTH 的状态自引用不变。
- 单主公式是否直接内联到 caller 是独立优化，本重构不以它为修复手段。

### 输出

- 输出生产者仍是唯一普通变量，调用方目标只保存引用。
- 生产者和目标各自使用自己的逻辑形状；写入目标时执行统一 assignment。
- 嵌套输出、重复生产/写入和非法目标诊断不变。

### 状态

- 状态函数按静态调用实例和逻辑数组元素拥有独立状态。
- 形状分析在状态分配前完成，状态槽由变量自己的逻辑形状决定。
- Euler/RK4、INITIAL/PREVIOUS、Delay 和 IntegratedState 使用同一布局，不需要 caller owner。

## 5. 迁移步骤

1. 为展开 AST 建立独立形状分析测试，覆盖上表和普通变量声明兼容性。
2. SimulationPlan 改为从 Document 声明或公式分析建立各变量自己的逻辑布局；Compiler/Runner 不再读取 ExpandedVariable 的 caller 字段。
3. MacroExpander 删除 context.dimensions 及 ExpandedVariable 的 evaluationDimensions/assignmentDimensions，保留名称、公式、输出和状态展开。
4. 处理 SELF、@n 和裸 Dimension；数组列表入口按参考结果实现或明确拒绝，不保留隐式 LHS 广播。
5. 完成直接公式/宏公式差分、参考模型、Euler/RK4 和全量回归。
6. 同场景 profile 编译和运行，确认形状分析没有造成异常编译成本或把重复工作转移到运行期。
7. 更新正式设计、NEWS 和 history；内联另行设计。

## 6. 验收矩阵

- Total(2) 与 SUM(2) 在标量/数组目标中一致。
- Identity(N) 与直接 N 一致；PySD 已验证两者均为 [1,2,3]。
- 标量/数组/多维、不同顺序、下标、切片、转置、归约和 RANK。
- 默认参数、嵌套宏、多内部公式、多个输出、输出单求值。
- 随机、IF 提前求值、INITIAL/PREVIOUS、DELAY、VSMOOTH 和直接 INTEG 对照。
- Stock/Flow 守恒、Euler/RK4、历史 Run、错误/取消、QDS/XMILE/MDL 持久化。
- 展开变量无 owner/caller 布局字段，普通与生成变量使用同一执行协议。
- Release 后 Debug 的 all-test-targets 和 CTest 全量通过。

## 7. 当前停止点

本文只确定目标语义和迁移边界。数组列表作为宏实参、@n 的复杂形状循环以及形状分析的接口位置需要在实施前验证；未解决时不得直接编码。未经明确授权不提交、合并或推送。

## 8. 用户确认的最终职责与直接删除的执行影响

MacroExpander 只做字面语义展开：实参/形参绑定、宏体替换调用、生成名称唯一化、主返回/输出连接和递归检测。维度、广播、布局、状态分配、拓扑调度和优化都不归它管；谁处理维度也不需要 Expander 知道。不得保留 context.dimensions 或任何替代性的 owner/ScopedFormula 元数据。

直接删除 ExpandedVariable 的维度字段会暴露以下现有执行依赖，必须在 Plan/Executor 同步修正：

1. 原始目标声明维度当前由 ExpandedVariable 副本读取。compileSimulation 已持有 Document，应由 Document 直接建立 Plan 的 assignment 目标，不经 Expander 复制。
2. 当前 Simulation 将展开公式放入全局独立拓扑队列，逐项重置 scope。`#x=N`、SELF、@n 等公式因此失去原公式已有的 EvaluationContext。语义上展开前后整体 context 相同，删除字段后必须停止这种脱离调用公式的执行方式，而不是补回变量元数据。
3. INTEG/INITIAL/DELAY 等每元素状态当前按编译期形状预分配。动态 Value 方案不改变变量数、DAG、ValueArena 或 Run 历史，只需在 Plan/Executor 按实际 ArrayValue 或原始目标声明处理每元素状态和形状变化。
4. ArrayLayout 只可能是 Plan 的可替换执行优化，不得为了保留它而让 Expander 继续处理维度。

这些影响不是保留 Expander 维度职责的理由，也不是新增静态形状分析的默认理由。先修正执行步骤，再做优化。

### 第 2 点的现有对照

通用 `evaluateExpanded()` 通过 reader 递归求值依赖公式，所有公式共享同一个 EvaluationContext，不需要 owner 或 caller 布局。只有 Simulation 的独立全局拓扑队列丢失了这份已有 context。这说明问题出在调度实现，而不是宏展开语义。

## 9. 逐函数/运算整体求值审计

用户要求不得先假设逐元素拆分有必要。对当前所有 AST 节点和函数族的实际实现审计如下：

| 节点/函数族 | 整体求值能力与当前位置需求 |
| --- | --- |
| Number、普通变量、TIME/DT/PI、DimensionElement | 已有；不需要当前位置 |
| 二元算术/比较/逻辑、普通一元、转置 | 已有；使用操作数自身维度 |
| IF/IF_THEN_ELSE | 已有；标量短路或完整数组分支 |
| 通配、区间、普通下标 | 已有；数组自身 dimensions/shape 足够 |
| 裸 Dimension | 整体模式形成位置网格；逐元素模式才读取 indices |
| @n、Dimension 下标 | 整体模式可保留维度；逐元素模式才读取当前位置 |
| 普通数学、双参数 MAX/MIN、XIDZ/ZIDZ | mappedFunction 内部遍历，不需外层拆分 |
| STEP/PULSE/PULSE TRAIN/RAMP | 时间读取与数组位置无关 |
| RANDOM/NORMAL/LOGNORMAL/POISSON/EXPRND | 内部按逻辑顺序逐元素取样 |
| SUM/MEAN/STDDEV/SIZE/MAX/MIN/RANK | 直接处理完整数组 |
| Lookup | 对完整数组逐元素映射 |
| INITIAL/REINITIAL/PREVIOUS/SAMPLE IF TRUE | indices 为空时自行遍历全部缓存状态 |
| INTEG/INTEGR/FORECAST/TREND | currentElement=false 时自行遍历全部元素 |
| DELAY/DELAY FIXED/DELAY1/3/N/DELAYP/SMOOTH 系列 | 内部循环设置并恢复 elementIndex，不需外层逐项调用 |

结论：当前函数没有需要 Simulation 在外层先拆成 result[A]/result[B]/result[C] 的语义需求。状态 elementIndex 由函数内部整体遍历设置即可。Simulation 的逐元素循环是当前目标形成实现，不是函数要求，并造成了展开公式的 context 和提前广播问题。

### 最终实施路径

- Expander 仅做字面展开，不保存或处理任何维度、owner、布局或调用上下文。
- Evaluator 对普通/展开公式整体产生 double 或携带自身维度的 ArrayValue。
- Assignment 按 Document 中原始目标的声明形状广播、重排、绑定列表和校验。
- 每元素状态在 Run 内按实际输入 Value 建立逻辑布局；形状在 Run 中变化时明确报错，不重置已有状态。
- ValueArena、变量 DAG 和 Run 历史继续按变量/Value 工作，不做静态形状分析。
- ArrayLayout 仅是 Plan/Run 的执行信息，优化器以后可修改它而不影响展开语义。
- 用直接公式与宏公式差分、随机顺序、Euler/RK4 和全量回归验证，不再引入 owner、ScopedFormula 或 ExpandedVariable 维度字段。

## 10. 实施结果

- Expander 已删除 context.dimensions 及 ExpandedVariable 的全部维度/assignment 字段，只保留字面名称、公式、参数、主返回和输出展开。
- Compiler 直接从 Document 建立原始目标 ArrayLayout；Runner 对普通/展开公式整体求值，Assignment 统一执行标量广播、上维/异序重排和目标校验。只有显式元素公式按固定下标逐项执行。
- Delay/Cached/Integrated 的每元素状态在各 Run 的计划副本中按实际 Value 建立逻辑形状。标量状态可在首个推进前广播，shapeLocked 后不兼容变化明确失败；共享 SimulationPlan、ValueArena 和 Run 历史不变。
- 修复动态结果容器仍按编译期大小分配的问题；Debug 栈、小规模复现和正式 64 元素状态宏回归均保留。修复 mappedFunction 整体数组形成、标量初值广播、PREVIOUS 标量到数组扩展、异序状态映射和低维输入扩展。
- 最小回归覆盖 Total(2)、Identity(N)、随机参数、INITIAL/PREVIOUS、输出、Stock/Flow、SAMPLE IF TRUE 双向上维、TREND 低维初值、直接上维赋值和形状变化错误。PySD 验证直接 N 与 Identity(N) 均为 [1,2,3]。
- 两轮有效 profile 中普通数组 Euler 约快 57.5%，Delay 约快 6%–9%，状态宏约快 2%；标量/时间/随机/部分宏路径存在回退，动态布局有额外分配。最终异常高负载轮次保留但未用于收益计算。详见 `docs/profile/literal-macro-expansion.md`。
- 两个 process skill 已补充“修复场景通过后才能拆插桩/清输出”的验证顺序。Release 和 Debug 的 all-test-targets/CTest 均 18/18 通过。

未实施内联或其它后续优化；未提交、合并或推送。
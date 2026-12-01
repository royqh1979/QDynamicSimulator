# 常量语义与 Run 元数据分类整体重构计划

创建时间：2026-12-01 17:16:23 +0800

状态：**已完成第 8/9 节的源 AST 简化；此前广义 AST+DAG 推导未实施。Release 与 Debug 全量均 18/18。待提交，未合并或推送。**

拟用分支：`refactor/constant-classification`；当前不创建分支，不修改生产代码。

## 1. 背景与已确认问题

当前 `isConstantFormula(QString source)` 位于 `src/core/src/formula/Formula.cpp`：重新解析源文本，只接受数值字面量及其外层一元正负号。它不是通用的“编译期常量”或“运行期不变量”分析。

该谓词目前承担两种不同职责：

1. **NOISE SEED 输入限制**：`compileSimulation()` 要求非负整数字面量，不能使用变量或一般常量表达式。
2. **Run 结果元数据分类**：`SimulationRunner::run()` 与 UI `SimulationController::start()` 分别调用它构造 `RunVariableInfo::constant`，供结果变量过滤和 Runs Compare 使用。

由此产生以下结构问题：

- 同一个名称含混的谓词同时表示“数值字面量语法”和“结果变量是否常量”。
- 同步 Runner 与异步 Controller 各自重复分类，缺少单一权威结果。
- 每次运行重新解析公式源文本，尽管 Plan 已经持有展开 AST。
- 宏输出目标的 AST 只是生产者引用。为让数值常量输出仍被识别为常量，`MacroExpander` 当前复制生产者的 `Formula::source()` 给目标；源文本因此成为隐式分类通道。
- 直接变量引用、宏主返回、宏输出、嵌套输出及一般常量表达式没有得到统一、显式的分类规则。

当前常量标记只影响结果元数据和 UI，不表示执行器已经进行常量折叠或从运行期求值中排除常量变量。

## 2. 首先区分语义

重构前必须审计并分别定义下列概念，不得继续用一个 `bool constant` 自动涵盖：

| 概念 | 需要回答的问题 | 当前相关场景 |
| --- | --- | --- |
| 数值字面量公式 | 源公式是否仅为数值及一元正负号 | NOISE SEED、当前结果分类 |
| 编译期可求常量 | 不读取模型变量、时间或 Run 状态即可确定值 | 潜在编译优化，当前未实现 |
| 初始化后时间不变 | 初始化完成后是否在整个 Run 中保持相同值 | 潜在调度/结果语义，当前未实现 |
| 结果展示中的 Constant | 结果列表过滤和 Runs Compare 应采用哪一种上述语义 | 当前实际采用数值字面量规则 |

本次已明确改变结果 Constant 的定义：不再以“源文本是数值字面量”为目标，而是**在宏展开和依赖 DAG 建立后，根据 AST 与 DAG 倒推编译期可证明的常量**。因此 `1 + 2`、常量变量引用及满足规则的函数结果都应纳入 Constant；这是有意修正现有分类过窄的问题，不是附带优化。

NOISE SEED 等要求字面量语法的输入仍保留独立限制，不跟随结果 Constant 扩大。

## 3. 目标模型

1. 数值字面量语法检查只服务明确需要字面量的输入限制，名称和接口不得暗示一般常量分析。
2. 结果 Constant 的唯一权威属于不可变 `SimulationPlan`，在宏展开和 AST 绑定阶段之后由编译器计算；同步与异步入口只读取同一结果。
3. 如果最终确认需要多种常量语义，应使用分别命名的属性或分类，不增加含义重叠的平行布尔值。
4. `RunVariableInfo` 继续作为 Run 自持有的不可变值元数据，不保存 Document、Plan、Formula 或 AST 指针。
5. `ExpandedVariable::formula()` 只描述展开后的实际公式；源文本不再承担常量分类的隐式传输职责。
6. 宏输出目标只保存生产者引用及其自身诊断，不复制生产者 AST、issues 或为分类复制 source。
7. 源 Document、原始 AST、原始 EntityId 和持久化内容保持不变；历史 Run 的元数据不可被后续重编译改写。
8. 本重构不引入常量折叠、不调整变量拓扑或状态布局，不改变 Euler/RK4 数值语义。

### 3.1 AST + DAG 推导算法

分类放在 `SimulationCompiler::compile()` 已生成绑定 AST/依赖关系、运行期 DAG 拓扑排序完成之后。此时 BoundReferenceNode 已提供 StateSlot，BuiltinCallNode 已提供 FunctionSignature，宏参数、主返回和输出均已成为普通变量，不再需要名称查找或宏专用规则。

逻辑上从每个输出变量的 AST 倒推：引用沿 DAG 读取目标变量的常量属性，节点按自身规则组合。实现使用 StateSlot 对应的不可变结果表和记忆化，或按既有拓扑序等价计算，保证每个变量只定值一次，复杂度为 O(AST 节点数 + DAG 边数)。不得重复建立另一套依赖图，也不得在运行时重新解析源文本。

基本规则：

- Number 及一元正负号：常量；其它一元/二元运算在所有语义操作数均为常量时是常量。
- 模型变量引用：采用目标 StateSlot 已计算的属性；普通多层引用和宏输出引用自然递归到实际生产者。
- 数组字面量、下标、切片、转置、逐元素运算和归约：按 AST 操作数推导；当前 Run 元数据只表示整个 ArrayValue 是否恒定，不建立逐元素平行分类。
- Stock 是状态，不按 initialEquation 或当前流量碰巧为零判为 Constant。普通公式型 Variable 使用运行期 DAG；Flow 是否进入 UI Constant 范围由消费者审计决定。
- 代数环、未知引用、无效节点和不支持语义不得被默认为常量；只有成功生成 Plan 后才发布分类。

第一版只判断“是否可证明为常量”，不计算具体数值。IF、逻辑短路等采用保守规则：条件及两个分支均为常量才判常量；根据常量条件选择单分支属于后续常量求值优化，不在本计划中。

### 3.2 函数语义是必要输入

“非随机函数且参数为常量”不是充分规则：TIME/STEP/RAMP 依赖时间，INTEG/DELAY 等具有状态，即使全部参数为常量也可能随时间变化。FunctionStateKind::None 同样不能表示纯函数，因为时间和随机函数也可能属于 None。

因此函数注册信息必须明确提供常量推导能力，至少区分：

1. 全部语义参数为常量时结果必为常量的纯且时间无关函数；
2. 随机、时间或外部输入导致的非常量函数；
3. 需要专属证明的状态或特殊函数。

Lookup 使用独立节点规则：只有不可变定义和常量输入均满足时才可判常量。INITIAL、PREVIOUS、DELAY、INTEG 等不得按普通纯函数统一放行。实现应读取结构化签名/节点能力，不新增函数名比较或另一套 NodeType。

### 3.3 方案比较与选择

- 当前源文本字面量判断最简单，但分类过窄、重复解析并产生 source 隐式耦合，予以取消其结果分类职责。
- 只遍历 AST 虽可处理运算，却会重复承担引用定位、依赖遍历和环处理，不如使用已有绑定 AST + DAG。
- 运行后比较采样值只能证明本次采样碰巧相同，受步长、随机和收敛影响，不能作为 Constant 定义。
- 完整常量求值/折叠能力更强，但当前只需要分类，不引入其数值错误面和优化复杂度。

因此选择绑定 AST + 运行期 DAG 的保守推导，并将结果存入 Plan。

## 4. 必须审计的分类矩阵

至少明确并测试以下输入在“字面量检查”和“结果 Constant”中的各自答案：

- 普通数值：`0`、`-1`、`+8.123e-10`；
- 一般表达式：`1 + 2`、函数调用、时间函数、随机函数；
- 普通变量直接引用及多层引用；
- 宏参数、默认参数、主返回和内部变量；
- 数值常量宏输出、非常量宏输出、嵌套输出和多个输出；
- 标量与数组，包括数组字面量和 Apply-to-All；
- Stock、Flow、Lookup、Data 和空公式；
- 无效公式与编译失败模型；
- NOISE SEED 的字面量、变量引用、表达式、负数、非整数、非有限值和越界输入。

同时审计 `RunVariableInfo::isConstant()` 的全部消费者：结果图变量过滤、Workbench 选择和 Runs Compare，确认每处真正需要哪一种语义。

## 5. 迁移步骤

1. **行为保护**：把现有公式、宏输出和 UI 分类行为固化为测试；记录必须保持与计划变更的行为。
2. **边界定稿**：完成上述矩阵和消费者审计，确认已选定的 AST + DAG 定义在 Flow、数组及特殊函数上的边界，再确定 Plan 中的最小表示。
3. **编译期分类垂直迁移**：在绑定 AST 和运行期拓扑排序完成后生成不可变分类结果；同步 Runner、Controller、Worker 和历史 Run 全部读取同一元数据来源，删除两处重复源文本分类。
4. **拆除隐式 source 通道**：在分类不再依赖它之后，删除 MacroExpander 为输出目标复制生产者 source 的行为；保留目标引用、SourceSpan 和单次求值语义。
5. **字面量接口归位**：NOISE SEED 继续使用明确的字面量限制；调整调用方、测试和 profile，不改变其合法输入集合。
6. **清理**：删除不再使用的旧谓词、重复分类入口和兼容通道，不保留两套并行常量定义。
7. **同步文档**：实施完成并验证后，再更新 `docs/design/` 的当前权威设计和 NEWS；本计划补充实际过程与结果。

## 6. 验证与性能边界

功能验证至少覆盖：

- 上述分类矩阵及同步/异步入口结果一致；`1 + 2`、多层常量引用和常量纯函数调用按新定义识别为 Constant；
- 数值常量宏输出仍进入 Runs Compare，且不会误入只允许非常量的结果变量列表；
- 时间、随机、外部输入和未获专属证明的状态函数不得误判；非常量输出、嵌套输出及 Euler/RK4 行为不变；
- 宏实参和输出仍只求值一次，Euler/RK4、数组、状态和历史 Run 结果不变；
- 源 Document/AST 不变，Plan 移动后分类稳定，历史 Run 元数据不变；
- QDS/XMILE/MDL 往返不发生非预期分类变化；
- NOISE SEED 的全部现有合法与非法输入边界不变；
- Release 后 Debug 的 `all-test-targets` 与 CTest 全量通过。

性能 profile 至少分别记录：

- 小模型和含大量宏/输出模型的编译耗时；
- 元数据组装耗时及 `isNumericLiteralFormula`/解析调用次数；
- 常量分类迁移前后的变量数、输出数、checksum 和运行耗时；
- 确认重复解析被消除，同时没有把新的名称查找或遍历引入运行热路径。

没有热点证据时不追加缓存、索引或常量求值优化。

## 7. 非目标与停止规则

- 不实现数值常量折叠、常量值传播、运行期求值消除或新的优化器；本计划只传播“是否可证明为常量”的分类属性。
- 不借重构改变数组广播、宏字面展开、输出生产者单次求值或积分语义。
- 不顺带处理 Release `editor-commands/connectToolTargetsFlow` 的独立 GUI 回归阻塞。
- 语义矩阵、消费者需求或 Plan 所有权存在争议时停止实施，先更新本计划并重新评审。
- 本次只提交计划文档；后续未经明确批准不开始实现、合并实现或推送。

## 8. 当前用途复核与简化讨论（尚未形成新实施决定）

当前 Constant 判断只有以下实际用途：

1. `RunVariableInfo::isConstant()` 标记数字字面量形式的普通 Variable，供 Graph 变量列表过滤和 Runs Compare 数值/单位比较。
2. NOISE SEED 使用同一谓词表达“必须写成数字字面量”，再检查非负、整数、有限和范围；这是独立的输入语法约束。
3. 公式 profile 对该谓词做单独测量，不构成额外产品功能。

当前它不执行常量折叠、不减少 DAG 节点、不实现普通变量初始化后复用，也不改变 Euler/RK4 数值。普通非 Stock 变量同时进入 initializationRoots 和 runtimeRoots；ValueArena 的三个区域是当前/下一步/RK 阶段工作区，CachedValueNode 只服务 INITIAL/PREVIOUS 等状态调用。

待讨论的缩小方向是：既然 Run 元数据只需识别用户显式声明的原始全局 Variable 的数字字面量公式，就只对这类对象分类，不推导宏生成变量、一般运算、变量引用或函数结果。这里的“全局”指 Document 中用户声明的模型变量，不是 C++ 全局对象。

该方向可能带来的简化包括：不再为宏输出目标复制生产者 source、不让生成变量参与 Constant 分类、同步/异步入口共享同一原始变量判断结果。NOISE SEED 继续只遵守字面量规则。以上均为讨论事项，尚未决定接口、实施步骤或是否修改现有计划状态；不得实施 AST + DAG 广义常量推导。

## 9. 源 AST 分类与 SimSynth 用途（讨论结论，待实施）

Constant 分类需要服务编辑器中的滑动条资格和后续 SimSynth，因此不能只在 Run 或 SimulationPlan 中提供，也不能依赖宏展开后的 source。它属于源 Document 中用户声明的普通 Variable。

分类可在公式解析后由现有 AST 直接完成，不必调用完整 analyzeDocument() 或建立 DAG：根节点为 Number，或外层仅为一元正负号，即为可调的数值字面量参数。是否保存派生标志是后续实现选择；不得为这一 O(1) 判断默认增加缓存失效机制。

同步 Runner、异步 Controller、编辑器和 SimSynth 应读取同一源级定义。若核心 Runner 只持有 Plan，则在编译时把已经分类的原始变量身份传入 Plan/Run 元数据，不再让两个运行入口分别重新解析 source。

MacroExpander 生成变量不参与分类；输出目标没有自己的数字字面量公式时不是 Constant，因此可删除为分类复制生产者 source 的行为。该规则不改变 Stock/Flow、一般表达式、变量引用或函数结果的分类。

该分类只回答“是否是用户显式声明、可作为参数调节的数字字面量 Variable”，不承担编译期常量求值、运行期一次计算、常量折叠或函数 constexpr 推导。滑动条范围、SimSynth 执行与界面均为独立功能。

## 10. 后续 SimSynth 与 Plan 复用方向（独立功能，不属于本次实施）

当前普通公式编辑仍必须推进 simulationRevision。即使修改前后都是数字字面量，AST 的 NumberNode::value 也已变化；DAG 和变量布局不变不代表旧 Plan 的数值正确。

后续必要功能 SimSynth 需要避免连续调参时重复展开、建图和绑定。目标不是放松现有 revision 规则，而是把“模型结构”和“本次会话参数值”分离：

- Document 中用户声明的数字字面量 Variable 是可选调参数；滑动条只写当前仿真会话的参数覆盖值，不在连续拖动时回写 Document 或产生 undo 记录。
- Plan 保存不依赖具体参数数值的结构、DAG、状态布局和绑定关系；Run/SimSynth 会话持有独立参数值。具体参数引用节点或槽映射在专项设计中确定，不在当前分类简化中增加 NodeType。
- 只有参数覆盖值变化时复用 Plan；原始公式、变量类型、依赖、数组、宏、Lookup 或设置变化仍使 Plan 失效。
- 普通编辑器直接修改公式仍推进 simulationRevision；SimSynth 的临时覆盖不改变源 Document，也不修改既有历史 Run。
- 滑动条范围、步长、连续调整频率、取消/失败和结果发布节奏在 SimSynth 专项设计中确定，并通过真实交互测试与 profile 验证。

当前 Constant 分类简化只提供统一的源参数身份，不实现上述执行机制。

## 11. 简化实施结果

- `isConstantFormula(QString)` 已删除，改为 `isNumericLiteralFormula(const Formula&)` 直接读取已有 AST，规则仍只接受 Number 和外层一元正负号，不重新解析 source。
- `Document::isConstantLiteralVariable(id)` 只识别用户原始普通 Variable；表达式、引用、Stock、未知 ID 和无效公式均不识别。该源接口可供后续滑动条和 SimSynth 使用。
- SimulationPlan 保存原始 Constant Literal 的 EntityId 稀疏集合，同步 SimulationRunner 与异步 SimulationController 都通过 `isConstantLiteralVariable()` 读取，删除两处独立的 source 解析和分类。
- MacroExpander 输出目标只保留生产者 Reference，不再复制生产者 source/issues；无自身数字字面量公式的宏输出目标不再是 Constant。所有生成变量均不参与分类。
- NOISE SEED 改用现有 Formula AST 的字面量谓词，非负、整数、有限和范围检查不变。普通公式修改仍按既有规则推进 simulationRevision；未复用包含旧 NumberNode 数值的 Plan。
- 新增 Document 源分类测试及宏/Run 元数据一致性测试。Document 专项 19 项、宏展开专项 15 项，公式、宏和仿真专项全部通过；Release 与 Debug 的 all-test-targets/CTest 均 18/18。
- 新增 FR-607 滑动条参数入口和 FR-308 SimSynth 实时调节需求。本次未实现控件、参数覆盖或 Plan 复用执行机制。
- `profile-formula` 改为测量已有 AST 分类。1000 次分类由文本解析基线 0.8409 ms 降至两轮 0.0275/0.0162 ms；绝对收益很小，主要价值是职责和一致性。仿真 checksum 不变。后续异常高负载轮次保留在 `docs/profile/constant-classification.md`，不用于性能结论。

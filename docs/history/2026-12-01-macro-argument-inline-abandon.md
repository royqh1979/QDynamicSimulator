# 宏参数编译期内联设计

创建时间：2026-12-01 09:45:09 +0800

分支：`fix/macro-argument-dimensions`。

状态：**已放弃。**第 11 节标志、第 12 节 caller 布局及内联方案均不实施；由 `2026-12-01-macro-expansion-redesign-done.md` 记录最终字面展开、整体 Value 与动态状态设计。

## 1. 目标与概念边界

这里的 inline 是：对可证明等价的实参，不再生成独立的宏形参 ExpandedVariable，而是在展开 AST 中直接用实参引用或字面量替换形参引用。

例如：

```text
VSMOOTH(source, 2)

当前：
#input = source
#time = 2
#VSMOOTH = INTEG((#input - #VSMOOTH) / #time, #input)

标量场景内联后：
#VSMOOTH = INTEG((source - #VSMOOTH) / 2, source)
```

它不是：

- C++ `std::move` 替换；
- 求值器目标槽输出协议改造；
- 任意表达式的文本替换或 AST 复制；
- 宏主返回、局部变量或输出生产者内联。

本轮只优化**输入形参**。状态调用的每个静态实例仍保留自己的主结果和内部状态，输出参数仍引用唯一生产者。

## 2. 当前问题与约束

当前每个显式实参和实际使用的默认实参都会生成参数变量。这保证：

1. 实参在要求的求值点只求值一次，形参多次引用只读取同一 StateSlot。
2. 参数公式先于宏体求值，即使形参只位于 IF 的某一分支，也不会因此变成惰性实参。
3. 参数变量使用调用处的 dimensions，标量实参可以先广播成数组，再供 SUM、下标或其它整体操作使用。
4. 参数、默认值、嵌套调用、输出、历史和诊断都复用同一 ExpandedModel。

内联不能破坏上述可观察语义。特别地：

- `Square(RANDOM(0,1)) = x*x` 不能变成两次随机取样。
- `IF condition THEN x ELSE 0` 不能把原本会发生的实参求值和错误改成分支相关。
- `VSMOOTH(STEP(3,1),2)` 不能把 STEP 复制到多个求值点。
- 数组调用中的 `SUM(2)` 与“先形成具有调用处维度的参数数组，再 SUM”可能不同，不能把所有字面量直接视为等价。
- 异序数组虽然 Canonical 数值布局相同，但按位置下标和结果元数据仍可能不同，不能只凭元素数相同就内联。

## 3. 内联分类

### 3.1 本轮允许：直接模型变量引用

实参经 caller 展开后必须只是一个 ReferenceNode，并且能在当前 ExpandedModel 中定位到具体变量；TIME、DT、PI、Dimension、DimensionElement、SELF 和未解析外部名称不在本轮入口中。

还必须满足：

```text
source.dimensions == callSite.dimensions
```

这意味着：

- 标量变量 → 标量调用：允许；
- 数组变量 → 维度及顺序完全一致的数组调用：允许；
- 标量 → 数组调用：保留参数变量，维持广播语义；
- 异序或维度集合不同：保留参数变量；
- SELF：保留参数变量，避免把 owner 从参数变量改成宏内部方程变量。

允许同一变量在宏体内读取多次。Simulation 的同一求值阶段中 StateSlot 只读且不变，多次读取与先读取到参数槽等价，不重新执行变量公式。

### 3.2 本轮允许：标量调用中的 NumberNode

只有 `callSite.dimensions.isEmpty()` 时才内联字面量。数组调用中的字面量继续形成参数变量，避免改变整体数组运算、广播和维度元数据。

### 3.3 本轮保留参数槽

以下全部不内联：

- 任意 Unary、Binary、Call、Conditional、Subscript、Range、ArrayLiteral 等复杂表达式；
- 含随机、状态、历史、INITIAL、PREVIOUS 等语义的表达式；
- 只出现一次但位于条件分支中的复杂表达式；
- 数组调用中的标量、字面量、TIME 或其它特殊引用；
- 无法确认变量身份或 dimensions 的引用。

后续若 profile 证明有必要，可另行设计“单次使用 + 无条件求值位置 + 无状态 + 维度等价”的复杂表达式内联。本轮不预留平行执行器或新 NodeType。

## 4. 通用求值与仿真优化的边界

`expandSimulationModel()` 还服务于通用 `evaluateFormula()` 测试辅助通道。通用 reader 的调用次数可观察，现有测试也使用读取计数证明实参只求值一次；直接把同一外部变量读取复制到多个位置会破坏这一约定。

因此建议：

- 默认逻辑展开继续生成全部参数变量，供通用求值使用。
- `compileSimulation()` 在同一个 MacroExpander 内开启直接参数内联选项，不把另一套展开算法复制到 SimulationCompiler。
- 两种表示共用 AST、依赖、诊断和执行器；差别仅是已证明等价的参数槽是否保留。不是第二套模型语义或运行期路径。
- 不为该选项增加模式相关的函数分类；是否内联只由上述实参规则和 Simulation 状态只读保证决定。

该方案比展开后再次全模型扫描更简单：参数角色、caller 上下文和实参 AST 在展开时都已知，安全内联的参数一开始就不追加到 ExpandedModel，不需要删除后重建索引。默认逻辑展开与仿真优化必须做结果等价测试。

## 5. AST 所有权与替换规则

- 源 Document、MacroDefinition 和原始 AST 永不修改。
- 显式实参先按 caller ExpansionContext 展开，再判断能否内联；caller 的局部变量因此先解析为其实际展开引用。
- 内联绑定保存展开后的 Formula/AST 所有权；每次形参引用生成一个新的 NumberNode 或 ReferenceNode，不让多个父节点共享 unique_ptr。
- 本轮只有两种节点，不需要建立通用 AST clone 子系统，也不增加平行节点表示。
- 保留实参的 SourceSpan。内联引用可以使用形参出现位置作为外层调用位置，但被代入节点自身的 span 必须仍指向实参。
- 默认参数按现有从左到右规则展开；引用前序形参时，若前序参数已内联，则代入其实际节点，否则引用已生成变量。不得通过名称猜测绑定关系。
- 嵌套宏逐层应用相同规则； caller 内联实参在传给 callee 前先具体化，不能形成悬空的局部名称引用。

## 6. 依赖、状态、历史和诊断不变量

- 删除的是编译器生成的参数变量；原实参变量及其 EntityId、nameKey、历史完全保留。
- 被内联参数的 `#...>形参` 元数据和历史不再生成。不能接受这一公开结果列表变化，就不能删除参数槽；不得以隐藏 UI 项的方式假装兼容。
- 宏主结果、局部变量、输出目标、状态调用点和每个数组元素的身份/状态数量不变。
- 初始化与运行期依赖直接指向原实参变量；拓扑顺序、INTEG initial 断环和 Euler/RK4 阶段结果不变。
- 参数仍遵守实参的初始化/运行期阶段；内联不引入 RunConstant 或 InitializationOnly 分类。
- 普通状态区在每阶段只读，直接变量多次读取不改变数值；复杂或动态公式仍由参数槽保证单求值。
- 未知变量、无效数组、重复输出、递归等编译诊断不被跳过或转移。错误所属生成参数消失时，需用测试确认仍定位到实际调用/实参，而不是伪造已删除变量。

## 7. 实施步骤

1. 在 MacroExpansion 增加默认关闭的直接参数内联选项；仅 `compileSimulation()` 开启，通用展开行为不变。
2. 将参数绑定显式区分为“生成参数变量”和“安全内联公式”，沿用同一 ExpansionContext，不新增 AST NodeType。
3. 实现直接模型变量和标量字面量规则，默认参数和嵌套调用复用同一绑定过程。
4. 保持主返回、输出和状态展开不变；编译后的变量布局在展开完成后一次性进行。
5. 先完成结构/语义测试，再测量；不顺带做复杂表达式、C++ move、RunConstant 或目标槽求值改造。
6. 完成后更新 `call-resolution.md`、数组设计、NEWS、profile 和本 history；默认逻辑展开与仿真优化两种表示都需验证。

## 8. 测试矩阵

### 8.1 展开结构

- 标量 `VSMOOTH(source,2)` 不再生成 input/time 参数变量，INTEG 直接引用 source 和 NumberNode。
- 数组同维直接变量内联；数组字面量、标量到数组、异序数组均保留参数变量。
- 宏主返回和内部变量仍存在；同一宏多个调用点状态独立。
- 默认参数、前序参数引用、嵌套宏、数组元素方程和 Stock initial 中的调用均正确。
- 原始 Document、公式文本、SourceSpan、EntityId 不变。

### 8.2 求值语义

- 直接变量多次读取与未优化结果一致；默认通用展开的 reader 仍只调用一次。
- `Square(RANDOM)`、VSMOOTH(STEP)、IF 中参数、状态嵌套、INITIAL/PREVIOUS 保持求值次数和结果。
- Euler/RK4 的标量/数组结果与未优化展开逐项一致。
- 输出参数和 DELAYP 不重复计算；重复生产/写入和递归诊断不变。
- 标量广播、SUM/MEAN、位置下标、异序维度和不兼容维度保持原结果/错误。
- 优化后 Run 不再含已内联的内部参数，但原变量、宏主结果、输出和历史数值完整。

### 8.3 诊断与持久化

- 保留调用点和实参 SourceSpan；非法实参、未知名称、无效数组和重复输出仍有明确诊断。
- QDS/XMILE/MDL 持久化不保存优化 AST，源模型往返不变。

## 9. Profile 与停止点

使用现有 Release 工具，固定同模型、同编译器、同 checksum：

- `profile-integrated-state`：直接 INTEG 与 VSMOOTH 的标量/数组、Euler/RK4 对比，记录总耗时、每元素步和分配。
- `profile-formula`：分别记录逻辑展开、仿真优化展开和编译耗时，确认没有把运行期收益变成明显编译回退。
- `profile-output-parameters`：输出宏结果和分配不回退。

基线/候选采用交替多轮；若耗时方向与调用/分配证据冲突，沿用 Euler 回退分析中的循环对齐控制实验，不直接添加永久编译 flags。

完成后依次执行 Release、Debug 的 `all-test-targets` 和 CTest。自审后停止等待审核；未经明确授权不提交、合并或推送。

## 10. 数组参数维度审查：当前实现确认有误

讨论中发现原设计把“宏参数继承调用目标 dimensions”误当成必须保护的语义。实际代码在 `MacroExpansion.cpp:245` 将 caller dimensions 放入实例上下文，并在 `:254` 用该上下文创建全部参数变量，所以 LHS 的维度被传播给实参。

新增 `TestSimulation::macroArgumentsKeepTheirOwnDimensions()`，同一 Document 中定义：

```text
N = {A,B,C}
Total(x) = SUM(x)
result[N] = Total(2)
direct[N] = SUM(2)
```

当前 Release 实测：

```text
direct = [2,2,2]
result = [6,6,6]
```

正确行为应由实参自身决定：标量 2 不先继承 LHS 的 N；SUM(2)=2，最终结果再广播为 [2,2,2]。直接公式与宏公式当前结果不一致，构成独立实现错误。

PySD 3.14.2 对 `Total(2)` 的翻译将实参保存为 `{"x": lambda: 2}`，宏内部直接执行 `sum(x(), dim=[])`，只在 `result[N]` 外层将宏返回包装成 N 数组，没有把 N 传播给 x。其标量 SUM 自身抛出 `AttributeError: 'int' object has no attribute 'dims'`，因此不能把 PySD 当作该 SUM 数值已经运行通过的证明；但生成代码明确证明其参数维度规则。另一个 `Identity(2)` 宏在同一参考实现中实际运行得到 `result[N]=[2,2,2]`，验证最终结果广播位置。

Vensim 下载文档 `docs/references/vensim/mdl-format.md:256` 说明宏形参定义不能带下标、调用时可使用 subscripted values；`:334-363` 展示宏主/内部变量按调用处形成，但没有规定标量实参先继承 LHS 维度。当前行为没有参考依据。

### 对内联设计的影响

- 不再把“数组调用中的字面量必须保留参数槽”作为正确规则；它来自当前错误实现。
- 内联单主公式中的标量字面量反而符合参考语义，例如 `result[N]=Total(2)` 应等价于 `result[N]=SUM(2)`。
- 参数维度应由实参表达式及 caller 的表达式求值上下文决定，最终结果才按 LHS 广播；不能继续无条件使用 `context.dimensions`。
- 复杂表达式的维度推断需要单独形成完整规则，不能用当前错误行为代替。
- 本轮先停止于审查和失败回归测试，不修改生产代码，也不以全量测试通过标记完成。后续应决定先修正宏参数维度语义，再实施内联，还是把两者作为一个有完整测试覆盖的语义重构。

## 11. 已否决的 bug 修复方案：直接求值参数 Value

用户明确语义不变量：表达式按自身含义求值，只有执行 `=`、写入目标变量时才进行标量广播、数组列表绑定和目标维度校验。内联工作暂停，先修复参数提前广播。

不采用第 10 节曾考虑的完整静态维度推断。它会把 Evaluator 已有的标量/数组规则复制到 MacroExpander，并继续引入调用目标维度的特殊判断。

目标实现：

- MacroExpander 仍生成参数变量和公式，保持实参单求值、默认参数、依赖、输出及通用展开结构。
- ExpandedVariable 对参数公式增加“直接形成整个 Value”的执行标记，不新增 AST NodeType 或平行求值器。
- 当表达式不使用 caller 数组作用域时，SimulationRunner 用空 scope 对参数公式整体求值一次，直接保存标量或 ArrayValue，不按 LHS dimensions 预分配数组。
- 变量引用、字面量、普通标量/数组运算、归约、时间/随机/状态调用均由现有 Evaluator 自然产生 Value；参数变量不提前广播。
- 只有实际包含裸 Dimension、DimensionPosition 或 ArrayLiteral 的表达式才使用 caller dimensions 的逐元素路径，因为这些节点本身需要当前数组位置或列表绑定上下文。
- 宏主结果和内部变量仍按调用目标 dimensions 形成，最终写入目标时沿用现有广播和校验。
- 通用展开求值已经按参数公式自然产生标量/数组；本修复使 Simulation 与其一致，而不是增加另一种宏语义。

判别与回归至少覆盖：Total(2) 与 SUM(2) 一致、复杂标量实参、数组实参归约、默认参数、嵌套宏、直接数组 COW、Euler/RK4、随机参数只求值一次且不被 LHS 扩展成独立数组样本，以及现有输出/状态语料。

内联不在本次 bug 修复中实施。

### 否决原因

该方案给 ExpandedVariable 增加 `evaluateWholeValue` 标志，以绕过 Runner 根据 dimensions 预先形成目标数组的行为。审查后确认这属于补丁：

- dimensions 已同时承担 caller 求值作用域和 assignment 目标形状，新标志没有消除双重职责。
- 普通计算、函数、归约和宏调用不应使用不同的 assignment 语义。
- `usesCallerArrayScope()` 又为 Dimension、ArrayLiteral 等建立了一套参数专用分支，增加而不是减少规则。
- 标志让参数变量的声明维度、实际 Value 类型和历史表现进一步分离，模型不变量更不清晰。

相关 MacroExpansion.h/.cpp 改动已撤回；`TestSimulation::macroArgumentsKeepTheirOwnDimensions()` 保留并继续失败，直到根因修复。

下一轮设计必须从职责分离开始：公式求值只产生 Value；普通变量、宏参数和输出目标的 assignment 由统一协议处理；caller EvaluationScope 与目标 ArrayLayout 不得再共用同一个 dimensions 字段。不得先加参数类别标志绕过。

## 12. 当前实施模型：求值作用域与可选赋值目标分离

用户确认这不是宏专用优化，而是所有模块都应遵守的职责边界。最终采用以下结构：

### 12.1 ExpandedVariable 的两类信息

- `evaluationDimensions`：公式在 caller 的哪个数组作用域求值，只服务于 Dimension、DimensionPosition、ArrayLiteral 和当前元素访问。
- `assignmentDimensions`：可选的目标声明维度。存在时才在结果写入阶段形成/校验目标 ArrayLayout。

原始模型变量及宏主/内部方程同时具有二者，均由原变量或调用点的声明维度确定。宏参数只有 evaluationDimensions，assignmentDimensions 为空；形参没有由 LHS 赋予的目标形状。

这不是第 11 节的执行绕路标志，而是明确区分“表达式上下文”和“可写目标”两个事实。普通标量目标的空数组与参数的无赋值目标不再混淆。

### 12.2 统一求值与 assignment

- 无赋值目标的参数公式在 caller EvaluationScope 中整体求值一次，直接保存返回的 double 或 ArrayValue，不做目标广播。
- 有赋值目标的变量继续使用统一目标写入：标量目标要求 double；数组目标处理标量广播、列表绑定、维度顺序和兼容性。
- 普通运算、内置函数、归约、随机和状态函数不因出现在参数中而改变求值规则。
- 不再增加 `evaluateWholeValue`、`usesCallerArrayScope` 或参数专用表达式类型推断。

### 12.3 整体作用域中的当前维度引用

为了统一整体求值，裸 Dimension 在 scope.indices 为空时生成当前维度位置在完整 evaluationDimensions 上的值网格，而不是报“需要当前元素”。例如 scope 为 N={A,B,C} 时，N 的整体值为 [1,2,3]；多维作用域中按对应维坐标重复。指定 scope.indices 时仍返回当前元素标量。

这属于 Dimension 表达式自身的求值语义，不是参数广播。ArrayLiteral 同样只读取 evaluationDimensions；只有实际 assignment 才读取 assignmentDimensions。

### 12.4 状态、历史和布局

- 状态编译可以使用 evaluationDimensions 确定调用表达式的状态布局，但不把它当作参数赋值目标。
- 所有非空 evaluationDimensions 都可建立共享的 ArrayLayout 几何映射，供 CachedValue/状态及目标写入使用；是否存在 assignmentDimensions 决定是否在实际写入时形成目标数组。参数历史根据实际 Value 保存标量或数组。
- 宏主/内部状态和每个数组元素的实例身份不变；输出生产者和目标仍按统一引用与 assignment 协议处理。
- 源 Document、持久化和通用展开 AST 不变。

验收继续使用第 10 节失败测试，并补充复杂表达式、数组实参、默认/嵌套、随机单求值、裸维度、多维网格、Euler/RK4、输出和状态回归。完成后才讨论内联。

## 13. 修复结果与 profile

生产实现已按第 12 节完成，不包含第 11 节标志或 AST 扫描。原失败测试现为通过：Total(2) 与 SUM(2) 均为 [2,2,2]。新增复杂标量、数组归约、默认参数、嵌套、裸 Dimension、多维网格、随机单求值后广播、参数 INITIAL、异序参数/目标和既有状态回归。`core-simulation` 43 项、`core-array-evaluation` 11 项专项通过。

与包含直接数组 COW 的 `c663a03` 交替两轮 `profile-integrated-state 100 1000 64 smooth_macro`：

- 数组 Euler 总耗时分别由 7759.488/7823.994 ms 降至 5791.748/5884.497 ms，约减少 25%；分配减少 100,200。
- 数组 RK4 分别由 25871.250/26035.888 ms 降至 23169.073/23240.979 ms，约减少 10.4%–10.7%；分配减少 400,200。
- 所有数组 checksum 不变，标量分配不变。详细数据和参考语义边界见 `docs/profile/macro-argument-dimensions.md`。

正式设计已同步 `formula-analysis.md`、`call-resolution.md` 和 `array-access-and-computation.md`，NEWS 已更新。内联仍不属于本轮交付。

最终 Release 和 Debug 均重新构建 `all-test-targets`，CTest 各 18/18 通过。自审确认已删除第 11 节标志实现，无参数专用求值函数；ArrayLayout 几何继续供 CachedValue/状态和目标写入共用，可选 assignmentDimensions 是唯一是否形成目标数组的判定。未实施宏内联，未提交、合并或推送。
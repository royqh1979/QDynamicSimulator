# 公式分析器设计

## 1. 目标与边界

目标是在 `qds-core` 中提供独立于 UI 的公式词法、语法、符号和依赖分析，为方程检查、执行排序及后续仿真求值提供同一套权威表示。核心可以使用 QtCore，容器优先采用合适的 Qt 容器，但不得依赖 Qt Widgets 或画布对象。

权威语法依据为 `docs/references/xmile-1.1.html` 第 3.2～3.6 节。首阶段覆盖标量表达式；数组、宏、厂商方言和求值分阶段实现，不把 Vensim 特有行为误写成 XMILE 要求。

一条 `ModelElement.equation` 对应一棵 AST，不把整个模型拼成一棵表达式树。Stock 的初值、Flow 的速率、Auxiliary 的计算式和 Constant 的常量表达式共用语法，语义由元素类型决定。空方程允许表示外生输入，不生成 AST，也不报错。

## 2. 整体分析流程

公式 AST 不再由 ModelAnalysis 镜像持有。Document 在创建、读取或修改每条定义公式时，直接构建并替换对应的不可变 Formula；全局分析只遍历这些现有 Formula：

```text
Document 定义编辑 / save-load 源文本输入
│
├─ 本地公式构建（每个定义独立）
│  ├─ Formula 同时保存原始 QString、不可变 AST 和本地语法诊断
│  ├─ 普通公式、数组逐元素公式、宏体和默认参数使用同一表示
│  ├─ 本地解析不 Resolve 模型符号，因此无需前置定义
│  └─ 文本与 AST 原子替换；无效输入仍可编辑，不保留半成品状态
│
├─ analyzeDocument(const Document &)：全局分析
│  ├─ 遍历全部 ModelElement 和 MacroDefinition 的现有 Formula
│  ├─ 收集 Connector、Stock/Flow 的结构关系
│  ├─ 使用现有索引按需 Resolve，直接生成引用、宏调用关系和诊断
│  ├─ 不展开宏，不复制或拥有任何公式 AST
│  └─ 计算依赖闭包、数组完整性、未使用变量和代数环
│
└─ AnalysisReport（构建后不可变）
   ├─ DependencyGraph、StructuralUse 和 issues
   ├─ 只保存 EntityId、诊断及公式内 SourceSpan
   ├─ 不保存 Document/元素/宏/AST 指针，不含 ElementAnalysis 影子容器
   └─ 供 Validation 和后续执行器使用；ExecutionPlan 另行归运行期管理
```

Document 在编辑/读取阶段已经建立全部元素、维度、宏定义及 EntityId/nameKey 索引。本地 AST 构建与全局符号分析分离，因此文件顺序和前置定义仍不影响语义。`analyzeDocument()` 先准备完整定义和结构，再执行全局遍历，不得把 Flow 的结构收集与公式分析混成互相依赖的局部循环。未定义变量或宏仍分别报告诊断。

所有公式共用手写 Lexer 和 Pratt/precedence-climbing Parser，不引入第三方 parser 依赖。Pratt 实现右结合乘方、一元运算符、函数调用和 IF THEN ELSE，并保留每个节点与 QString 字符位置一致的 SourceSpan。源 AST 不执行宏展开；编译阶段另以 AST 克隆和语义替换完成静态展开，不做文本替换。直接和间接自递归在展开期明确拒绝。

AST 创建后不可变，只保存语法结构、规范化名称、字面量和 SourceSpan。Resolve 是按需过程，不在 AST 中写入 EntityId、函数目标、宏定义或签名，也不生成 Resolved AST。`validateDocument()` 只是返回 AnalysisReport.issues 的薄接口，不另建检查流程。

## 3. AST 与结果所有权

```cpp
struct SourceSpan {
    int begin = 0; // QString 字符位置，含 begin，不含 end
    int end = 0;
};

class FormulaNode {
public:
    FormulaNodeKind kind() const;
    const SourceSpan &span() const;
    virtual ~FormulaNode() = default;
};

class NumberNode final : public FormulaNode {
public:
    double value() const;
};
class ReferenceNode : public FormulaNode {
public:
    const QString &nameKey() const;
};
class UnaryNode final : public FormulaNode {
public:
    UnaryOperator op() const;
    const FormulaNode *operand() const;
};
class BinaryNode final : public FormulaNode {
public:
    BinaryOperator op() const;
    const FormulaNode *left() const;
    const FormulaNode *right() const;
};
class CallNode : public FormulaNode {
public:
    const QString &nameKey() const;
    std::size_t argumentCount() const;
    const FormulaNode *argument(std::size_t position) const;
    std::size_t outputCount() const;
    const FormulaNode *output(std::size_t position) const;
};
```

Conditional、Subscript、Range 等节点采用相同的私有状态和 const 子节点访问。集合节点只提供数量及按位置的 const 元素访问，不公开 `unique_ptr` 容器。Formula 私有持有原始 QString、AST 和 issues，构建完成后只读；公式变化时替换整个 Formula。

SubscriptNode 除有序下标外保存逐位置 reduction 标记，对应 Vensim 的 `dimension!`。它是下标属性，不新增 FormulaNodeKind；宏展开、编译和优化复制必须保留。普通下标求值始终保留该维，VECTOR SELECT 再消费归约信息。两个参数的同名归约维共享坐标，但一个参数的输出维与另一个参数的同名归约维是不同轴，不能直接按名称合并。

FormulaNodeKind 只表示 Number、Reference、Call、Unary/Binary 等表达式结构。引用解析结果由 ReferenceTargetKind 表示，调用解析对象由 CallTargetKind 表示；内置具体操作使用 FunctionId，状态协议使用 FunctionStateKind，支持性使用独立的 simulationSupported。四种语义不得互相代替，也不在 FormulaNodeKind 中复制 Bound/Delay/CachedValue/Unsupported 等值。AST 遍历先按结构 kind 分派，再按引用或调用 target kind 分派，不使用 dynamic_cast 失败链识别节点。

Literal 分类直接检查已有 AST，不重新解析 source。`isLiteralFormula()` 接受数字及其外层一元正负号，也接受元素均为 Literal 的数组；`isNumericLiteralFormula()` 和 `numericLiteralValue()` 限定标量数字。`Document::isLiteralVariable(id)` 仅对用户原始普通 Variable 应用通用 Literal 规则并排除特殊模型设置；`Document::isScalarLiteralVariable(id)` 进一步限定无维度标量数字，供 Plan 复用和 Slider 使用。表达式、引用、宏生成变量及没有自身字面量公式的输出目标均不属于源 Literal 变量。

上述代码块只表达 AST 的逻辑结构，不表示公开字段接口。正式类型必须通过私有状态和只读访问接口保证创建后不可变；可变构造仅属于 Parser 内部，外部不能取得可修改的子节点指针。AnalysisReport 也是完成后不可变的派生结果，构建期可变与完成后只读相互分离。FormulaIssue、ModelIssue、ArrayValue 和 EvaluationResult 同样按逻辑结果语义提供不可变边界；输入 DTO、EvaluationContext 和内部 Builder 不被迫采用同一接口。

Document 中的 ModelElement 和 MacroDefinition 唯一持有各自公式的 Formula，包括原始文本、AST 和本地诊断；同一宏体不得复制到调用方 AST。AnalysisReport 只保存 EntityId 关系、诊断和 SourceSpan，不拥有 AST 或 Document 对象指针。DependencyGraph 作为独立结果保存 EntityId，因此 AST 或 Document 对象地址变化不会使图失效。

普通编辑不提前引入绑定表或增量缓存。AnalysisReport 在需要时基于当前 Document 重新生成；只有 profile 证明重复名称解析或全局分析确实是瓶颈后，才可设计按定义修订号失效的外部缓存。ExecutionPlan 不属于 Document 或 AnalysisReport 的持久状态。

## 4. 标量语法

### 4.1 字面量与标识符

- 支持 XMILE 数字形式：`.375`、`14.`、`6E5`、`+8.123e-10`；正负号由一元运算符表达，不并入负数字面量。
- `:NA:` 作为 NumberNode 的 `-2^109` 字面量，用于 Vensim 缺失数据及 QUEUE AGE IN RANGE 的开放边界；与普通 NaN 区分。Data/NA 的完整目标边界见 [Data 与 NA 目标设计](data-and-na.md)。
- 未加引号的标识符遵循 XMILE 规则；中文等 Unicode 名称可以裸写，含空格或特殊字符的 display name 使用双引号及转义规则。模型元素的 display name 本身可以包含空格，公式引用规则不限制显示名称。
- 裸空格名称不依赖当前 Document 做最长匹配，避免新增或重命名变量改变同一公式文本的 AST。Vensim 等允许裸空格名称的外部方言在 I/O 边界根据完整符号表转换，具体规则见 [Vensim MDL 导入设计](vensim-mdl.md)。
- Lexer 保留原始文本，Resolver 在反转义后调用现有 `normalizeIdentifier()` 生成 nameKey，不另建名称规范。
- `{}` 内联注释被跳过，不生成 AST；未闭合注释给出位置明确的错误。首版不支持嵌套注释，遇到 `{` 即进入注释、遇到 `}` 结束。

### 4.2 优先级与结合性

按 XMILE 3.3.1 从高到低处理：

| 优先级 | 形式 | 结合性 |
| --- | --- | --- |
| 下标 `[]` | 左结合 | 保留 AST，数组语义后续处理 |
| 括号 `()` | 不改变 AST 优先级 | 必要时保留 span |
| 乘方 `^` | 右结合 | `a^b^c = a^(b^c)` |
| 一元 `+`、`-`、`NOT` | 右结合 | `NOT NOT x`、`-x^2` 按规范优先级 |
| `*`、`/`、`MOD` | 左结合 | MOD 语义另按 Knuth floored modulus |
| `+`、`-` | 左结合 | |
| `<`、`<=`、`>`、`>=` | 左结合 | 返回 0/1 |
| `=`、`<>` | 左结合 | 返回 0/1 |
| `AND` | 左结合 | 返回 0/1 |
| `OR` | 左结合 | 返回 0/1 |

不擅自加入 C 的 `==`、`!=`、`&&`、`||` 或三目 `?:`。

### 4.3 函数与条件表达式

- 普通调用：`ABS(x)`、`MAX(x, y)`。
- Vensim 输出参数使用 `name(inputs:outputs)`，CallNode 分别保存有序输入表达式和输出目标；输出目标不参与输入求值，编译时要求为可赋值引用。
- 无参数内置函数可省略括号：`TIME`、`PI`、`INF`。
- 条件语句：`IF condition THEN expression ELSE expression`，生成 ConditionalNode。
- `if_then_else(condition, then, else)` 作为可选函数形式由注册表处理。
- Lookup、命名图形函数、命名模型和数组平坦索引均先形成 CallNode，再由 Resolver 区分，不在 Parser 中硬编码为变量引用。

## 5. 按需符号解析与内置函数注册表

Resolve 是校验、依赖分析和求值需要名称语义时执行的遍历操作，不是必须保存的最终结果。Parser 不执行 Resolve；Resolver 使用当前作用域和现有索引完成查询，绑定只保存在当次调用的局部变量中，默认在遍历结束后丢弃，不回写 AST，也不建立平行名称索引或外部绑定表。

解析数据来源只有：

- 宏的局部参数、局部方程及展开期变量映射；
- Document 已有的 `nameKey → ModelElement/EntityId` 索引；
- Document 已有的维度、维度元素索引；
- 内置函数签名注册表；
- 宏的 `nameKey + 签名 → MacroDefinition` 索引。宏是可调用定义，但不为了复用索引而伪装成 ModelElement。

内置函数注册表包含：

```cpp
struct FunctionSignature {
    std::size_t minArguments = 0;
    std::size_t maxArguments = 0;
    FunctionId id = FunctionId::Unknown;
    FunctionStateKind stateKind = FunctionStateKind::None;
    bool simulationSupported = false;
    std::size_t outputCount = 0;
    bool inlineSafe = false;
};

const FunctionSignature *findFunctionSignature(const QString &nameKey);
QStringList builtinFunctionNames();
```

注册表覆盖 XMILE 3.5 全部内置函数的名称和参数个数，包括数学、统计、延迟、测试输入、时间及其它函数。分析阶段可识别全部签名，求值阶段复用同一注册表分派实现，避免函数列表散落。

解析规则：

1. 变量引用在宏体内先查当前宏的局部参数，再查全局模型变量；局部参数不分配 EntityId，也不生成模型变量依赖。
2. 调用名称通过内置函数注册表和宏索引查询，按 nameKey、实参个数及默认参数规则即时选择目标；CallNode 始终只保存名称和实参，不保存调用目标。
3. 依赖分析把当次查询结果直接转换为 EntityId 引用、宏调用边或诊断；这些独立分析结果不是 AST 的字段。
4. 求值使用相同的名称规则和索引：局部参数读取当前调用帧，全局变量按 nameKey 读取，内置函数和宏按名称及实参个数分派。
5. 未知名称分别报告未定义变量或未知函数，不把函数名误报为变量。
6. 图形函数、命名模型、厂商命名空间和数组平坦索引保留语法结构，按实际支持情况处理或给出明确诊断，不静默猜测。

## 6. 依赖图与结构关系

DependencyGraph 的边统一为 **dependency → dependent**，表示必须先求值的公式依赖。只从 AST 的变量引用和函数参数生成，不包括文字、内置函数名或注释。

宏不是 ModelElement，不作为 DependencyGraph 的伪 EntityId 节点。分析器另以具体宏签名节点记录“宏体/默认表达式的全局变量引用”和“直接宏调用”，再计算传递依赖闭包；源级分析可以用签名环表示递归关系，但仿真展开会拒绝直接或间接自递归。调用方的公式依赖包括全部实参引用、实际使用的默认表达式全局引用，以及被调宏及其可达宏的全局变量引用。这份源级依赖用于编辑校验和 Causes，不替代展开后的执行依赖图。

以下关系分开保存，不能混成一种依赖：

- `EquationDependency`：公式引用，用于代数环和后续执行排序。
- `CausalLink`：Connector 的因果关系，用于界面展示和未使用判断，不直接决定求值顺序。
- `StockFlowLink`：Stock/Flow 端点及流入流出关系，用于存量计算和结构检查，不直接当普通公式依赖。
- `StructuralUse`：上述关系及公式引用共同用于“未连接或未引用”检查，因此只有公式引用的变量不再被误报为未使用。

`CausalLink` 的方向是被影响者依赖于影响者时，映射为 from → to；StockFlowLink 不盲目转成普通公式依赖，避免错误解释 Stock 与 Flow 的计算顺序。

## 7. 诊断与现有 Validation 集成

扩展现有 `ModelIssue`，增加可选的 `code`、`SourceSpan`，保留 entityId、severity、message 和现有 UI 显示方式。诊断至少覆盖：

- 非法字符、非法数字、未闭合引号/括号/注释、缺少操作数或参数。
- 未定义变量、未知函数、错误参数个数。
- 不支持的命名模型、厂商命名空间及其它尚未实现的语义。
- 宏签名冲突、未知宏、错误参数个数和展开期直接/间接自递归；源级依赖分析可以表示递归调用关系，仿真编译以 `recursive-macro` 拒绝。
- 代数依赖环、未使用变量。
- 单位一致性检查后续复用同一诊断通道。

`validateDocument()` 使用 AnalysisReport，不再保留逐字符公式扫描和平行括号检查。不得在旧实现与新 AST 解析器之间维护两套公式语义。

## 8. 标量求值与共享函数注册表

内置函数集中在 `Function.h/.cpp` 注册，Analysis、SimulationBinder、DependencyAnalyzer、Optimizer 和 Evaluator 都通过 `findFunctionSignature()` 查询同一份参数个数、FunctionId、FunctionStateKind、simulationSupported、inlineSafe 和 FunctionDependencySpec；公式补全通过 `builtinFunctionNames()` 枚举同一注册表并转换为大写显示名称，不维护 UI 专用函数子集。无参数内置函数也由签名派生，不再维护独立名称集合或 FunctionCategory。别名可共享 FunctionId，但各自保留 nameKey 与 arity。注册表只描述固定语义和能力，不保存求值状态；编译和运行期不再通过 nameKey 字符串链识别具体操作。inlineSafe 只表示函数结果可参与单用纯表达式内联，调用次数、惰性位置和输出写回仍由 Optimizer 按 AST 上下文判断。FunctionDependencySpec 描述输出类别、参数读取阶段和是否要求拆分调度，见 [状态函数依赖审计与静态执行图设计](stateful-dependencies.md)。

`Evaluation.h/.cpp` 提供不依赖 Document 或 Qt UI 的同步标量求值，可使用 QtCore 容器：

```cpp
using VariableReader = std::function<std::optional<double>(const QString &nameKey)>;

struct EvaluationContext {
    double time = 0.0;
    double dt = 1.0;
    double startTime = 0.0;
    double stopTime = 0.0;
    VariableReader readVariable;
};

struct EvaluationResult {
    std::optional<double> value;
    QString error;
    SourceSpan errorSpan;
};

EvaluationResult evaluateFormula(const FormulaNode *node, const EvaluationContext &context);
```

变量通过 `ReferenceNode.nameKey` 和 `readVariable` 读取，读取器内部直接使用当前 Document 的既有名称索引；AST 不保存实体 ID。读取器缺失、名称未定义或变量无值均返回带源码位置的错误，不以零代替。Result 不持有 AST 或 Context 指针，调用方继续拥有输入对象。

本阶段支持：

- 数字、变量引用、正负号、NOT、四则运算、乘方和 Knuth floored modulus。按 XMILE 3.2.3，公式只有实数一种数据类型，当前统一使用 double；要求整数的位置后续按数值约束检查，不另设整数表达式类型。
- 比较、等式、AND/OR，按 XMILE 3.3 让逻辑结果严格为 0 或 1，非零值视为 true。
- IF THEN ELSE 与 `if_then_else`；AND、OR 和条件表达式只读取需要求值的分支。
- TIME、DT、STARTTIME、STOPTIME、PI、INF，以及 ABS、ARCCOS、ARCSIN、ARCTAN、COS、EXP、INT、LN、LOG10、LOG、MAX、MIN、SIN、SQRT、TAN。

数学函数使用 C++ 标准库的 double 语义；除零和定义域错误不替换为零，允许按 IEEE 754 产生 Inf/NaN。MAX/MIN 的单参数形式对标量返回参数本身，双参数形式返回较大/较小值。

INTEG/INTEGR 和预测函数仍返回明确的未支持错误；它们需要其它历史状态语义，不能因已登记函数签名而视为可求值。INITIAL/REINITIAL、SAMPLE IF TRUE 和 PREVIOUS 由 SimulationBinder 绑定状态槽后在仿真中求值，通用原始 AST 求值不伪造这些状态，见 [状态函数分类与节点设计](stateful-functions.md)。Lookup 已由独立阶段实现，见 [Lookup 模型与求解器设计](lookup.md)；STEP/PULSE/PULSE TRAIN/RAMP 见 [纯时间输入函数设计](time-functions.md)；RANDOM/NORMAL/LOGNORMAL/POISSON/EXPRND 见 [随机函数设计](random-functions.md)；DELAY N/SMOOTH N 及一阶/三阶别名见 [N 阶延迟设计](delay-functions.md)。数组函数、下标和转置已由后续数组阶段实现。仿真运行器复用 EvaluationContext 提供时间、变量存储和 Run 内随机流，不在 Evaluator 内隐藏全局状态；具体边界见 [仿真引擎设计](simulation.md)。

## 9. 数组模型、语法与分析

数组阶段先建立权威模型和持久化，再实现数组值求值；本阶段不把下标、通配或转置伪装成标量运算。

### 9.1 维度与数组变量

Document 拥有文档级 `Dimension` 值对象。维度具有 displayName、全局唯一 nameKey 和有序 `DimensionElement` 列表；numbered dimension 的元素保存 1 起始的显示序号和空 nameKey，named dimension 保存唯一的元素 displayName/nameKey。维度不是 ModelElement，不分配 EntityId，也不生成画布 Item。

维度通过统一 `m_dimensionIndex` 查找，与变量名称相互排斥；不同维度可以复用元素名，同一维度内不可重名。数组 ModelElement 保存有序维度 nameKey，允许同一维度重复出现以支持后续转置。维度一旦定义暂不提供删除或重命名，避免提前引入引用迁移复杂度。

```cpp
class ArrayElementFormula {
public:
    const QVector<std::size_t> &indices() const; // 每个维度的零基下标
    const Formula &formula() const;
};

// ModelElement 私有持有：
QVector<QString> dimensions;
QVector<ArrayElementFormula> elementFormulas;
```

Apply-to-All 数组只使用总体 Formula；non-Apply-to-All 数组只使用 `elementFormulas`。下标按维度顺序保存零基整数，不保存显示名称，因此维度元素重命名不会使持久下标失效。编辑过程允许逐元素方程暂不完整，Validation 报告缺失/重复；XMILE 导入要求完整覆盖。`setEquation()` 与逐元素方程互斥，修改维度会清空旧逐元素方程。Capture/Apply/Restore 和重命名公式引用更新同时覆盖两类方程。

### 9.2 下标 AST

新增 `WildcardNode`、`RangeNode` 和 `DimensionPositionNode`，不把 `*`、`:`、`@n` 编码成伪函数或特殊 Reference。SubscriptNode 的每个 index 可以是普通表达式或以上节点；Range 两端仍是表达式。Lexer 增加 `:` 和 `@`，Parser 只在下标位置接受通配、区间和维度位置，其它位置继续报语法错误。已有 `Location.Boston` 保留为带点的 ReferenceNode nameKey。

### 9.3 符号与依赖分析

Resolver 依次区分模型变量、维度、下标上下文中对应维度的元素，以及 `Dimension.Element` 限定元素。维度/元素引用不生成 EntityId 依赖，模型变量引用继续生成依赖。Wildcard 和 DimensionPosition 不生成引用，Range 递归解析两端。

Document 以 ArrayElementFormula 保存零基下标和对应 Formula。分析器直接遍历全部总体/逐元素 Formula，引用即时汇入 DependencyGraph 和 StructuralUse，不生成 ElementAnalysis 影子结果。DependencyGraph 仍是变量级图，不能精确表达不同数组元素之间的执行顺序。本阶段遇到含数组变量的候选环时不报告 `algebraic-cycle`，避免把 `A[Dim-1]` 等合法递推误报为自环；元素级依赖与执行排序在数组求值阶段单独设计，不声称变量级图可完成数组调度。

数组值与求值见第 10 节。Vensim 逗号数组初始化列表作为明确的厂商扩展处理，不误标为 XMILE 标准表达式。

### 9.4 持久化

QDS 在 model 前保存完整维度定义，每个变量保存维度引用及零基加一的逐元素下标。XMILE 使用标准 `<dimensions>/<dim>/<elem>`，numbered dimension 使用 size；变量逐元素方程使用 `<element subscript="..."><eqn>...`。导出 Apply-to-All 与 non-Apply-to-All 时分别写总体 eqn 或 element，不复制平行表示。数组下标中的命名元素按 XMILE 标识符规则转义。

## 10. 数组值与求值

完整的访问/计算分类和具体数组示例见 [Array 访问与计算设计讨论](array-access-and-computation.md)。

### 10.1 统一值与调用上下文

标量和数组共用一种求值结果，不维护数组专用 AST 或平行运算规则：

```cpp
struct ArrayData {
    QVector<QString> dimensions; // 有序维度 nameKey
    QVector<std::size_t> shape;
    QVector<double> values;          // 行主序
};
class ArrayValue {
    // 共享 ArrayData；const 读取共享，非 const values() 在不唯一时克隆
};
using Value = std::variant<double, ArrayValue>;
using VariableReader = std::function<std::optional<Value>(const QString &nameKey)>;
using DimensionReader = std::function<const Dimension *(const QString &)>;

struct EvaluationScope {
    QVector<QString> dimensions; // 当前公式的数组求值作用域，不是 assignment 目标形状
    QVector<std::size_t> indices;    // 为空表示整体求值，否则为当前元素零基下标
    QString self; // 当前方程元素的 nameKey，供 SELF 与普通变量共用读取入口
};

struct EvaluationContext {
    double time, dt, startTime, stopTime;
    VariableReader readVariable;
    DimensionReader readDimension;       // 返回对象仅需在同步调用期间存活
    EvaluationScope scope;
};
using EvaluationResult = std::optional<Value> + error/errorSpan;
```

ArrayValue 的维度长度等于 shape 长度，元素数等于各维长度乘积，Document/Evaluator 在边界检查这些不变量。ArrayData 在堆上由共享句柄持有，ExecutionStack、宏参数和结果只复制句柄，不复制三组 QVector 元数据。ArrayData 类型允许可变，普通函数参数只读，新结果必须创建独立对象；SHIFT IF TRUE 仅通过 ArrayShiftPlan 的可写目标和完整 DT 提交修改当前状态；非 const `values()` 在句柄不唯一时克隆，保证调用方修改结果副本不会反写输入或历史 Run。Result 不保存 Document、Dimension 或栈槽的裸引用。`readVariable` 与标量阶段一样接收 nameKey，并通过现有索引定位当前值；下标和数组运算不依赖 AST 中的语义绑定。

### 10.2 下标、作用域与切片

普通下标是 1 起始的整数实数，非整数、非有限值或越界按 XMILE 返回 0。命名元素和 `Dimension.Element` 转换为对应位置。不足的下标按尾部通配处理；全部下标为单值时返回 double，含通配/区间时返回保留所选维度的 ArrayValue，数据仍按行主序。

维度名和 `@n` 依赖 EvaluationScope：指定当前元素下标时转为单值；整体求值时，裸维度名生成该维度位置在完整求值作用域上的值网格，`@n` 在下标中相当于沿该维通配。多维作用域按对应维度坐标重复位置值。`@n` 取当前公式求值作用域的第 n 个维度。转置反转维度和 shape，并重排行主序数据，而不是只改显示。

### 10.3 广播与逐元素语义

标量对数组广播。数组按维度名称匹配，顺序可以不同；低维输入可扩展到包含其全部维度的目标，额外目标维度按逻辑位置重复。当前方程提供 scope.dimensions 时以它为输出顺序，否则采用数组操作数的维度顺序。维度冲突、目标缺少输入维度或 shape 不一致时返回错误，不按位置猜测。

算术、比较、逻辑、一元数学函数和双参数 MAX/MIN 逐元素执行；标量条件保持短路。数组条件的 IF/AND/OR 逐元素求值，不能沿用标量短路。数组条件分支和逻辑结果仍使用 0/1 double。

Delay 与 mapped functions 共用 Evaluator 内部的短寿命 ArrayElementView：参数只求值一次，维度映射在视图创建时建立，按 flat index 或已有坐标只读访问。相同布局直接行主序寻址，不分配映射或 strides；不同布局按维度名重排。读取当前元素不再重复求值 AST 或生成完整广播数组；只有真正产生数组结果时才分配 ArrayData。

通用求值和仿真统一使用逻辑行主序，EvaluationContext 不包含物理存储模式。相同维度顺序直接共享 flat；不同顺序按维度名映射。输出、归约/RANK 和随机取样不需要物理顺序恢复。

单参数 MAX/MIN、SUM、MEAN、STDDEV 对切片归约为 double，STDDEV 使用总体标准差（除以 N）；SIZE 返回元素数。RANK 返回按行主序平坦位置，可选次级排序数组先按维度名对齐。整体求值可直接计算普通 Apply-to-All 数组运算；需要按当前元素归约的公式由调用方设置 scope.indices 逐点调用，后续执行器负责遍历，不在 Evaluator 内隐藏循环状态。

### 10.4 Vensim 数组初始化列表

兼容 Vensim 在 eqn 中使用的扁平逗号初始化列表，新增 `ArrayLiteralNode` 保存有序标量表达式。列表只在公式根节点解释，逗号在函数参数和下标中仍保持原语法。求值必须有 scope.dimensions，按输出 shape 校验元素总数，数据按行主序生成 ArrayValue；指定 scope.indices 时返回当前元素标量。列表项允许表达式但不得返回数组，元素数不足或过多均报错，不做隐式截断/补零。

高级图形函数、队列/Conveyor、命名模型和外部 Data 等仍未实现；随机函数、DELAY/SMOOTH 和 CachedValue 历史状态按各自设计文档已经实现。宏按第 11 节在编译期静态展开，Expander 不处理维度、布局、广播或调用方布局。普通/展开公式整体产生自身 Value，原始目标的声明维度由 Document 直接进入 Plan，标量和数组元素共用同一求值、assignment 与状态协议。元素级依赖调度沿用上一阶段的明确边界，不因数组值可求值就声称完整仿真排序已完成。

## 11. 表达式宏

### 11.1 语义与唯一表示

宏采用自定义宏定义和**编译期静态展开**语义，不是文本替换，也不是运行时函数调用。它支持参数、默认参数、局部作用域、嵌套调用和多个输出；直接和间接自递归在展开期拒绝。

Document 以值对象保存 MacroDefinition；宏、参数、输出和局部定义都有 displayName/nameKey，参数可保存默认表达式。输出声明只保存接口名称，主返回、输出和内部变量统一保存在 MacroEquation 集合中，各自持有 Formula。宏不是 ModelElement，不分配 EntityId 或画布 Item。通用宏签名为 nameKey + 输入个数 + 输出个数，其中输出个数包含宏名自身的主输出；无输出参数的宏固定为 1，带输出的宏按声明增加。选择定义时结合实参个数、默认参数规则和调用所需输出个数，支持参数个数重载；同一签名不可重复，默认参数之后不得再出现必填参数。宏名与模型变量、维度相互排斥；输入不可定义或作为输出目标，主返回、输出和内部变量在同一局部作用域中保持名称唯一。

每个 MacroDefinition 唯一持有宏体和默认参数的 Formula，不经过 MacroAnalysis 转存。源 Document 和源 AST 始终保持不变；MacroExpander 在独立 ExpandedModel 中克隆并语义替换 AST，为每次静态调用生成参数、主返回、内部变量和输出实例。原始变量保留 EntityId，生成变量使用唯一 `#编号>名称#` 身份。展开结果只属于 SimulationPlan，不进入持久化。

### 11.2 分析过程

源级分析与执行展开是两个明确阶段，共用 Document 名称和签名规则：

1. 分析器先收集全部宏定义，分别解析宏体和默认表达式，建立 nameKey/签名索引。定义顺序无关，互相引用不需要前置声明。
2. 分析器遍历宏体，按需查询局部参数、全局变量、内置函数和其它宏调用，形成 AnalysisReport 的依赖、宏调用关系和诊断，不回写宏体 AST。
3. 展开器按静态调用树处理每个调用实例。实参或实际使用的默认参数生成独立变量，宏内名称替换为展开变量引用，输出直接绑定到最终目标。
4. 展开过程中沿当前调用链检测直接和间接自递归，以 `recursive-macro` 拒绝；同名不同签名重载不因此误判。
5. 未找到定义仍报告未知函数；签名重复、参数个数不匹配和非法默认参数仍报告普通分析诊断。单个宏或公式出错不阻断其它定义的源级分析。

### 11.3 展开后的统一执行

展开后的参数、主返回、内部变量和输出都是 ExpandedModel 的普通变量，参与同一套初始化/运行期分阶段依赖与固定任务图；状态输出和输入采样的边界见 [状态函数依赖审计与静态执行图设计](stateful-dependencies.md)：

1. 每个实参生成独立参数变量，保证表达式只求值一次；形参多次引用只读取对应 StateSlot。ExpandedVariable 不保存 caller 维度、evaluationDimensions、assignmentDimensions 或 owner；普通/展开公式整体求值后直接保存自身标量/数组 Value，原始目标布局由 Document 直接进入 Plan。
2. 默认参数可以引用已经展开的前序参数；只有实际缺失的实参使用默认表达式。
3. 宏内部方程的文本顺序不决定执行顺序，局部代数依赖与全局依赖统一拓扑排序；源级宏环仍由 Analysis 报告 `macro-algebraic-cycle`。
4. 主返回变量替换父公式中的宏调用；输出目标保存对生产者的引用，嵌套输出在展开期形成引用链。输出公式只求值一次，不复制公式或状态节点，也不需要 OutputReferenceStack 或 caller Frame。
5. 宏内 INTEG/DELAY/CachedValue 直接复用普通状态节点。每个静态调用实例和数组元素拥有独立状态，IF 只控制父公式分支，不改变静态实例归属。
6. ExecutionStack 只保存内置函数直接 Value 参数，ValueArena 只保存全局状态区；不再存在 MacroParameter/MacroLocal、LocalReferenceNode、ValueSlot、宏 Frame 或递归深度限制。

通用无编译 `evaluateFormula()` 不再通过 MacroReader 调用宏。确实需要直接求值含宏的 Document 公式时，先展开，再对展开 AST 使用同一 evaluateFormula；测试和 profile 共用集中辅助实现，不保留第二套宏执行语义。

### 11.4 宏修改与失效边界

宏定义是宏体源语义的唯一事实来源，调用方原始 AST 不变。修改宏体或默认表达式时，Document 只替换该定义的 Formula；后续全局分析重新生成 AnalysisReport，下一次仿真重新展开并创建新 Plan。已经发布的历史 Run 不受影响。

如果修改的是宏名、参数个数或默认参数布局，则重新解析相关 CallNode 的目标签名并更新参数个数诊断，源调用方 AST 的表达式结构仍不变。变量重命名等普通编辑按统一符号解析规则处理，不为宏另建名称迁移通道。

当前每次需要全局分析或仿真时重新生成 AnalysisReport/ExpandedModel，不使用跨编辑缓存。只有 profile 证明重新分析或展开成为实际瓶颈时，才讨论按源修订失效的缓存；不得恢复运行时宏调用或让 Plan 引用正在编辑的源 Document。

### 11.5 持久化与边界

QDS 使用 macro、parm、output 和带 target 的 eqn 保存同一接口及全部局部定义，不持久化 StateSlot、拓扑顺序或展开结果；MDL 按 `macro(inputs:outputs)` 导入和导出全部方程。XMILE 只导出仅含主方程的宏；输出参数或内部局部定义不能无损表达时明确拒绝，不静默丢失。真实 SDXorg 文件若只有调用而外部宏定义缺失，仍明确报告未知函数而不伪造定义。状态函数宏在展开后执行；显式 `$` 全局引用、外部 include、命名模型和厂商命名空间后续单独实现。

## 12. 测试与性能

### 单元测试

- 字面量、中文/空格/转义名称、注释、无参函数、参数个数和未知符号。
- AST 只保存语法结构、nameKey、字面量和 SourceSpan；校验、依赖分析和求值前后节点结构及源码位置不变，同一 AST 可在不同索引上下文中重新 Resolve，不携带旧实体或调用目标。
- 每个优先级的 AST 形状，重点覆盖 `a^b^c`、`-x^2`、MOD、比较/等式、AND/OR。
- IF THEN ELSE、嵌套调用、空方程、非法输入及 SourceSpan。
- 引用收集、结构使用、公式引用使用、依赖环、Stock/Flow 不误判。
- 按 nameKey 读取变量、实数与 0/1 逻辑值、负数 MOD、时间常量、数学函数、条件短路、Inf/NaN、变量缺失和未支持语义。
- numbered/named 维度、名称冲突、下标范围与重复检查、Wildcard/Range/@ AST、维度元素解析、逐元素依赖、Capture/Restore 及 QDS/XMILE 往返。
- 下标越界、命名元素、切片、转置、维度重排广播、逐元素作用域、数组条件、归约/RANK、切片内数学运算及不兼容维度错误。
- 数组初始化列表 AST、表达式列表项、行主序整体/逐元素求值、真实 Vensim 初始化模型及元素数/维度错误。
- 宏签名冲突、参数个数重载、默认参数引用前参、局部遮蔽、全局依赖及 QDS/XMILE 往返。
- 源模型公式和宏体始终保留 CallNode；展开结果使用独立 AST 和变量身份，源 AST/SourceSpan 不变。
- 实参在形参被多次引用时只求值一次，默认参数按静态实例求值且不能读取调用方局部参数；标量和数组实参均遵守相同规则。
- 直接和间接自递归均产生 `recursive-macro`；同名不同签名调用不误判，非递归嵌套调用树完整展开。
- 修改宏体或默认表达式后重新编译使用新定义，历史 Run 不变；多调用点、IF、数组元素及状态宏的 Euler/RK4 结果独立且一致。
- 现有 SIR、中文名称、重名检查及整个 Validation UI 回归。
- 修改解析器时开启 `QDS_ENABLE_XMILE_CORPUS_TESTS`，验证全部 SDXorg XMILE 文件；不支持结构明确分类，不静默跳过。

### 可重复 profile

建立 `profile-formula`：固定生成标量公式，分别测量 lex/parse、完整模型符号与依赖分析、纯语法 AST 求值，报告数量、总耗时和单公式耗时。求值数据包含使用现有索引进行名称解析的开销，不以预先写入 AST 的绑定规避测量。至少覆盖 1000 个不同复杂度公式，并验证 AST 节点数、引用数、图边数、求值结果数和校验和，避免编译器优化掉工作。

宏 profile 与普通公式共用可重复工具，分别测量不同调用深度、参数个数、默认参数和标量/数组实参的分析、静态展开及展开后求值耗时，同时校验返回值、实参读取次数和 checksum。展开变量索引必须增量维护，不能随变量数反复全表重建。若以后实现缓存，再单独测量宏修改后的失效与重展开成本；不得只报告运行速度而掩盖展开维护成本。

首个基线不预设未经验证的性能指标；后续优化必须比较同环境结果，不提前引入缓存、字符串池或派生索引。

## 13. 分阶段实施

1. **标量 AST**：Lexer、Pratt Parser、SourceSpan、基础节点和错误恢复，附完整测试和 profile。
2. **符号与依赖分析**：函数注册表、基于现有索引的按需 nameKey 解析、EquationDependency/StructuralUse、替换现有 validateDocument；解析绑定不写入 AST。
3. **求值准备**：复用 AST 和函数注册表实现标量求值、TIME/常量/基本运算及确定性测试。
4. **数组模型与分析**：Dimension、Apply-to-All/逐元素方程、Subscript、通配、区间、@ AST、符号依赖和 QDS/XMILE 持久化。
5. **数组与高级求值**：带维度信息的 ArrayValue、下标/切片、转置、Apply-to-All 广播、数组函数及元素级执行排序。
6. **宏静态展开**：源 AST 保留所有 CallNode，编译期完成参数/内部变量/输出展开、状态实例布局、依赖闭包和递归拒绝，删除运行时宏 Frame。
7. **Formula 与 AnalysisReport 归属**：Formula 随 Document 定义持有原始文本、AST 和本地诊断；以全局 AnalysisReport 替代影子 ModelAnalysis，不保留平行 AST 容器。
8. **兼容方言与外部定义（低优先级，暂缓）**：命名模型、外部 include、厂商命名空间和 Vensim 差异，待仿真核心闭环完成后再按需启动；逐项引用权威资料，不凭经验补语法。

每个阶段独立完成功能实现、单元测试、profile、Release 后 Debug 全量回归和审核，不把后续求值或数组工作提前混入首阶段。

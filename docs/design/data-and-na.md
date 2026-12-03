# Data 与 NA 目标设计

状态：阶段 A（NA 基础）、B（原始 DataSeries/DataPlan）、C（DataCompiler 与派生序列）和 D（NA 相关函数）已完成；阶段 E 已完成 GET DATA 查询、DIRECT 文本加载、DAT 导入 API、DIRECT 多维数组映射及数组 AT TIME/BETWEEN TIMES 查询。DAT 暂无 UI，其它数组统计查询、VDF/VDFX 和 Excel 仍未实施。性能见 [NA Profile](../profile/na.md)、[Data Profile](../profile/data.md) 和 [外部数据 Profile](../profile/external-data.md)。

## 1. 范围与依据

本设计只覆盖 Data 和 NA，不展开 SIMULTANEOUS、FIND ZERO、恢复运行或 REINITIAL。外部文件加载和 GET DATA/GET DIRECT 等函数由 [外部数据与 GET DATA 协议设计](external-data.md) 展开，本文规定其需要接入的核心边界。

依据为公开在线文档：

- [:NA:](https://www.vensim.com/documentation/na.html)：`:NA:` 是特殊数值 `-2^109`，可测试数据是否存在；图表忽略或跨点显示，表格显示为 `—`。
- [Variable Types](https://www.vensim.com/documentation/ref_variable_types.html)：Data 是独立变量类型；可使用空方程表示原始数据，或 `:=` 表示派生数据，只能依赖其它 Data 和常量。
- [Data Equations](https://www.vensim.com/documentation/dataequations.html)：Interpolate、Hold Backward、Look Forward、Raw 四种模型取数方式。
- [TIME SHIFT](https://www.vensim.com/documentation/fn_time_shift.html)、[CUMULATE](https://www.vensim.com/documentation/fn_cumulate.html)、[X IF MISSING](https://www.vensim.com/documentation/fn_x_if_missing.html)、[LOOKUP INVERT](https://www.vensim.com/documentation/fn_lookup_invert.html)、[LOOKUP SLOPE](https://www.vensim.com/documentation/fn_lookup_slope.html)。

XMILE 1.1 只有 stock/flow/aux，没有标准 DataVariable、原始时间序列或上述取数策略。QDS 必须完整保存这些语义，XMILE 映射不得把 Data 悄悄当成普通 Auxiliary 而宣称无损。

## 2. 核心类型：Data 独立于 Variable

采用已评审的独立核心类型，不使用 `Variable + VariableType + 可选 Data 属性`：

```text
ModelElement
├─ Stock
├─ Flow
├─ Lookup
├─ Variable          普通仿真变量：Auxiliary、Constant、INITIAL 等
└─ DataVariable      原始或派生 Data
```

`ElementKind` 增加 `Data`。这只是核心语义分类，不改变 Vensim 的交互概念：Data 与普通 Variable 可以共用 Variable 创建工具、画布外形和布局能力。XMILE 导入/导出在适配层把 Data 映射为 aux。

DataVariable 直接复用 ModelElement 的 ID、名称、维度、公式、单位和注释，不继承 Variable。它没有 Stock 初值、Flow 端点或普通 Variable 的逐阶段求值协议。

### 2.1 单一事实与不变量

DataVariable 拥有：

- `DataInterpolationMode`：`Interpolate`、`HoldBackward`、`LookForward`、`Raw`；默认 `Interpolate`。
- 原始 `DataSeries`，可以为空，表示尚未提供外生数据。
- 派生 Data 方程，继续由 ModelElement 的 Formula 持有。

约束：

1. 原始 Data 的公式为空；派生 Data 的公式非空且不保存原始序列。不能同时存在两个可写数据源。
2. 派生序列不存回 Document，避免原始定义与派生结果双写；它由 DataCompiler 生成并由 Plan 持有。
3. 数据类型、取数方式、原始序列和方程都经过 Document 编辑接口，参与 Capture/Apply/Restore、撤销/重做、复制粘贴和 QDS 持久化。
4. Data 类型及其内容变化推进 simulationRevision；仅不影响数据或仿真的布局变化不推进。
5. DataVariable 的公式、维度和原始序列变更后旧 Plan 不可继续使用。

## 3. NA：明确的数值哨兵，不是普通 NaN

### 3.1 表示

使用 Vensim 规定的精确 double 值：

```cpp
missingValue() == -0x1p109  // -2^109
isMissingValue(value)
```

哨兵构造和判断只在核心数值接口中定义一次，调用方不得复制十进制近似值或自行比较 NaN。

- `:NA:` 仍由 NumberNode 表示，不新增 FormulaNodeKind。
- NumberNode 保存 missingValue，不再保存 `quiet_NaN()`。
- Value 仍为 `variant<double, ArrayValue>`；ArrayValue 仍保存 `QVector<double>`，不增加 NA variant 分支、掩码或平行数组。
- 普通 NaN、无穷大、非法数学结果和求值错误继续走现有协议，不与 missingValue 等同。
- QUEUE AGE 等已经使用 `:NA:` 作为开放边界的函数改用 isMissingValue，不再用 `std::isnan` 判断。

### 3.2 求值边界

不自行发明一套覆盖所有函数的“NA 代数”：

1. 字面量、标量赋值和 IF THEN ELSE 被选分支必须原样保留 missingValue，Run 历史按原值保存。禁止把标量 NA 广播成数组；在 `broadcast()` 边界明确报错，不生成广播数组，也不对 ArrayValue 做逐元素 NA 预扫描。
2. `=`/`<>` 必须支持官方示例中的 `data = :NA:`：两个 NA 相等；NA 与普通数值不相等。
3. 普通仿真函数是否接受、传播或返回 NA，按函数签名和官方协议逐项审计。未审计函数收到 NA 时明确报错，不得把 `-2^109` 当作普通大数产生貌似合理的结果。
4. Data 方程的“输入不可用”与普通仿真算术分开处理。派生 Data 在输入不完整时按 Data 可用性协议不形成结果，而不是对哨兵做普通算术。
5. LOOKUP INVERT/SLOPE、VECTOR LOOKUP mode 5/6/8/9、XIDZ/SINTEG 等具有明确 NA 参数的函数分别实现其协议，不用全局 NaN 规则代替。

### 3.3 输出与持久化

- Run 保存原始 missingValue，不转成空 optional、0 或普通 NaN。
- QDS 数值列表使用 `:NA:` 标记，读取后恢复精确哨兵；不得以长十进制文本破坏往返。
- 表格显示 `—`；图表忽略 NA 点或按现有连线策略跨点，不把 NA 画成巨大负数。
- Vensim TAB 兼容输出使用空字段；诊断和调试输出可显式写 `:NA:`。
- SDXorg `tests/na/test_na.mdl` 与 `output.tab` 是首个外部黄金场景。

## 4. DataSeries：Document 的原始序列

### 4.1 值结构

逻辑结构如下，具体 C++ 接口按现有不可变值对象风格实现：

```text
DataSeries
├─ times: QVector<double>       严格递增、有限
└─ values: QVector<Value>       与 times 等长，标量或 ArrayValue
```

- 每个序列对应一个 DataVariable；数组样本的维度和形状必须与变量定义一致。数组样本中的单个元素可以为 missingValue；标量 missingValue 表示整个样本不可用。
- 时间不得重复或无序；空序列合法；所有时间使用模型 Time 的时间轴。
- 没有样本表示该时间没有数据；显式 missingValue 样本同样表示不可用数据。插值锚点只能使用有效数值样本；数组按元素独立判断有效性，不把 NA 元素送入插值算术。
- DataSeries 发布后不可变。Plan 可以通过 COW 共享原始序列，Document 编辑必须替换值而不是修改旧 Plan 可见的内容。
- DataSeries 创建时同时确定并保存 `hasMissingArrayElements` 元数据；它只表示序列是否包含数组元素 NA，与数值一起不可变，不是另一份样本或掩码数组。无缺失序列不需要在每次取数时逐元素检查。
- 为让 Document 使用 Value/ArrayValue 而不依赖整个求值器，可将现有值定义提取到独立的 core 值头文件；不得复制另一套数组或 NA 表示。

DataSeries 不是 SimulationRun 历史：前者是模型输入，后者是运行结果。二者不得共享可写历史容器。

## 5. 模型取数协议

Plan 中的 DataDefinition 保存不可变 DataSeries 和取数策略。模型公式在任意初始化、Euler/RK 阶段时间 `t` 读取 Data 时：

| 模式 | 两个有效样本之间 | 数据范围外 |
| --- | --- | --- |
| Interpolate | 线性插值 | 使用最近有效端点，不外推 |
| HoldBackward | 使用 `sampleTime <= t` 的最近有效值 | 与 Interpolate 相同，使用最近有效端点 |
| LookForward | 使用 `sampleTime >= t` 的最近有效值 | 与 Interpolate 相同，使用最近有效端点 |
| Raw | 只有存在有效样本的精确时间点返回该值，其余为 NA | NA |

[Data Equations](https://www.vensim.com/documentation/dataequations.html) 明确三种非 RAW 方式在原始范围外一致，因此首个有效样本之前统一使用首值，最后有效样本之后统一使用末值，不做外推；实现以公开协议复核该端点行为。

首版使用不可变序列上的二分查找，不在 Run 中保存隐藏游标。数组精确点（包括 Raw）返回原 ArrayValue，保留其中的 NA 元素；非 Raw 取数按元素独立寻找前后有效样本，并分别应用表中的端点和插值规则。某元素没有有效样本时该元素为 NA。`hasMissingArrayElements=false` 的序列以一次元数据查询进入原始插值路径，不执行逐元素 NA 分支；含缺失序列在一次结果数组遍历中同时完成 NA 检查和插值，全部有效时直接返回，发现 NA 后才转入逐元素查找。HoldBackward/LookForward 只有相邻锚点含 NA 元素时才进入逐元素查找。只有 profile 证明查找是热点后，才能增加按阶段复用的游标，并保证 RK 回退、多个 Run 和取消不会读错。

## 6. 派生 Data 与 DataCompiler

### 6.1 独立编译阶段

在普通仿真绑定之前增加职责单一的 DataCompiler：

```text
Document / 原始 DataSeries、Data 方程和普通仿真定义
  ↓
DataCompiler
  ├─ 校验 Data 类型、原始序列和公式
  ├─ 建立 Data-only 依赖图并诊断环
  └─ 按原始样本时间求值派生 DataSeries
  ↓
MacroExpander → Optimizer（普通仿真公式，不改变 Data 语义）
  ↓
DataPlan 登记：保存 series、取数策略、owner 和 ownerSlot，分配稳定索引
  ↓
Simulation Binder：把 Data 引用绑定到 DataPlan 索引
  ↓
DependencyAnalyzer：Data 只进入外生 Causes，不进入普通求值拓扑
  ↓
ExecutionScheduler：只调度普通初始化/运行期任务
  ↓
不可变 SimulationPlan
```

- 派生 Data 只能引用 Data 和编译期常量；普通 Auxiliary、Stock、Flow、TIME、随机函数和状态函数不得进入，除非官方协议明确允许并另行审计。
- Data-only 图与 Simulation 初始化/运行期图分离，不通过把 Data 塞进普通变量拓扑来伪造执行顺序。
- DataCompiler 只负责数据 DAG、派生序列和诊断，不读取外部文件，不做宏展开，也不创建运行期状态。
- DataCompiler 的输出先由 Plan 取得所有权，再进入绑定；Binder 不再次计算派生序列。

### 6.2 时间轴与可用性

普通派生 Data 使用输入 DataSeries 样本时间的排序并集，不使用模型 DT 网格：

- 某时间没有任何输入数据可用时，输出为 NA。
- 普通表达式要求所需的全部输入可用；任一必要输入缺失时，该点输出 NA。
- 常量在所有时间点可用，但不能凭空为全空输入集合生成时间点。
- 每个输入序列在同一派生方程求值中只读取一次；数组保留自身维度，广播在 Data 运算时处理。

`X IF MISSING(expr, NUMBER)` 是专门的 Data 可用性协议，不是普通的 `IF(expr=:NA:,NUMBER,expr)`：

1. 仅允许作为整个 Data 方程，NUMBER 必须是数值常量。
2. 在至少一个输入有数据的时间，用 NUMBER 替换表达式中缺失的 Data 叶节点后求值。
3. 所有输入都缺失时输出 NA。
4. expr 只是单个 Data 引用时，按官方说明直接返回原序列，不用 NUMBER 替换其中的 NA。

### 6.3 序列变换

- `TIME SHIFT(data, shift)`：仅用于整个 Data 方程，data 是单一 Data 引用，shift 是数值/常量。正 shift 让当前时间看到未来，即 `output(t)=input(t+shift)`；样本时间轴相应左移。
- `CUMULATE(data)`：按有效数据点做纯累加，不乘时间间隔，保留对应时间点。
- `CUMULATEF(data)`：只在最后有效数据点保留最终累加值，其余时间为 NA。
- CUMULATE 跳过无效点并保留有效点的累计值；CUMULATEF 只让最后有效输入点携带最终累计值，其余点为 NA。公开资料没有 CUMULATE 数值输出，因此 NA 场景使用明确的独立序列验证，不宣称存在外部输出参考。

这些函数生成新的 DataSeries，不创建 Delay、CachedValue 或 SimulationRun 状态。

## 7. 仿真绑定、存储与 Run

### 7.1 各层保存什么

```text
Document
├─ DataVariable::rawSeries       原始输入，允许为空
└─ Formula                      派生 Data 定义，不保存派生结果

DataCompiler 输出
└─ 派生 DataSeries               只在编译期存在，完成后转移给 Plan

SimulationPlan::DataPlan
├─ series                       原始或派生的不可变序列
├─ interpolationMode            模型取数策略
├─ owner                        原 DataVariable EntityId
└─ ownerSlot                    输出变量在 ValueArena 中的固定下标

SimulationRun / Runner
├─ ValueArena                   当前阶段各变量的 Value，包括 Data 当前采样值
└─ Run history                  按 SAVEPER 保存的输出历史，不是 DataSeries 的可写副本
```

- Plan 可以 COW 共享原始 DataSeries；Document 后续编辑不得修改旧 Plan 可见内容。
- DataSeries 不存入可变 Run 状态。每个 Run 有自己的 ValueArena，Data 当前值在该 Arena 的 ownerSlot 中。
- 每次初始化或 Euler/RK 阶段先选择当前状态，再按该阶段 time 采样 Data 并写入 ownerSlot，然后才执行普通任务。普通公式因此不会读到上一个阶段或未初始化的 Data。
- Run 历史在输出点记录采样结果，发布后不可变；多个 Run 只读共享 Plan，不共享游标、插值临时结果或可变 DataSeries。
- Euler/RK4 各阶段按各自时间取数，取消和短末步不改变原始序列。

### 7.2 引用路径

不为 Data 增加 FormulaNodeKind。使用引用目标区分：

```text
ReferenceTargetKind::DataVariable
BoundReferenceNode::element()   现有目标载荷字段保存编译期 DataPlan 索引
EvaluationContext::readData(index, time)
```

- DataPlan 索引在编译期分配并同时建立 EntityId → 索引映射；运行期不再查名称或哈希。
- `readData` 直接按索引取得 DataPlan 并调用取数函数；EvaluationContext 复用当前阶段 time，返回 Value，数组共享不可变数据。
- Data 是普通公式中的外生输入，不需要逐阶段 Data 公式任务；DependencyAnalyzer 把引用放入外生 Causes，不进入普通求值拓扑。
- 调用方仍使用普通变量名、`series()` 和 `arraySeries()` 读取 Data 结果，不需要另一套展示或历史接口。

## 8. 持久化与互操作

### QDS

显式保存 Data 类型、取数方式、原始时间/值或派生方程、数组维度和 NA。QDS 是唯一保证无损的原生格式；旧 QDS 不含 Data 字段时仍按普通 Variable 读取。

### Vensim MDL

- `:=` 映射为派生 DataVariable，空方程外生变量映射为原始 DataVariable。
- `:INTERPOLATE:`、`:HOLD BACKWARD:`、`:LOOK FORWARD:`、`:RAW:` 映射到取数枚举；导出时反向生成。
- 普通 `=` 不映射为 Data。Data 类型不能由当前普通 Variable 的公式内容猜测。
- 外部数据文件名和加载由外部数据阶段实现；未加载的原始 Data 仍须保留类型和来源信息，不能变成普通空公式 Variable。

### XMILE

Data 在模型/视图中映射为 aux。原始序列、Data 类型和取数策略没有 XMILE 1.1 标准表示：若导出，必须给出明确的信息丢失诊断，或使用单独登记的厂商扩展；不得静默按普通 aux 导出后宣称无损。

## 9. 分阶段实施与验收

### 阶段 A：NA 基础

- 引入统一 missingValue，迁移 `:NA:` 和 Queue 开放边界。
- 覆盖标量、数组等值、NA 广播拒绝、IF、普通 NaN 区分、QDS/MDL、Run 历史和 SDXorg NA 黄金文件。
- NA 检查归入 `elementwise` 既有标量快速路径：二元先取得一次 lhs/rhs 标量指针并完成判断，再取得数组引用复用于各分支；一元入口直接使用已有 double。等值比较显式放行，数组不做 NA 预扫描，不在调用点复制检查逻辑。
- Profile 基础标量/数组 INTEG 和普通内置函数，确认哨兵判断没有造成稳定回退；同时记录调用次数、分配和 checksum。

### 阶段 B：DataVariable 与原始序列

- 完成核心类型、Document 编辑、QDS/MDL、DataPlan 和四种取数方式。
- 覆盖空/单点/多点、精确点/区间/范围外、显式 NA、数组、Euler/RK4、多 Run、撤销/重做、复制粘贴和 simulationRevision。
- Profile 编译、二分取数、数组 COW、Run 分配和无 Data 模型对照。

### 阶段 C：派生 Data

- 完成 DataCompiler、Data-only DAG、样本时间并集、X IF MISSING、TIME SHIFT、CUMULATE/CUMULATEF。
- 覆盖环、非法普通变量依赖、全空/全 NA、部分缺失、单引用 X IF MISSING、shift 正负号和不乘 DT 的累加。
- Profile 输入读取次数、时间轴合并、派生序列分配及 Plan/Run 隔离。

### 阶段 D：NA 相关现有函数

- 实现 LOOKUP INVERT/SLOPE 和 VECTOR LOOKUP 剩余模式，并审计 XIDZ 等明确 NA 参数及 Delay/IntegratedState 等状态函数的 NA 输入边界。LOOKUP、VECTOR LOOKUP、Delay/IntegratedState、Queue/Conveyor/DelayBatch、CachedValue 和 ArrayShift 的 NA 边界均已完成。SAMPLE IF TRUE 拒绝 NA 条件，纯缓存输入仍保存 NA；SHIFT IF TRUE 拒绝运行参数及实际移动区间中的 NA，未选中元素不受影响。
- 每项使用官方方程或示例结果，不把普通 NaN 当 NA。
- 无 NA 场景必须保持现有 checksum 和性能边界。

### 阶段 E：外部数据

按 [外部数据与 GET DATA 协议设计](external-data.md) 分阶段推进。外部文件在 DataCompiler 之前一次性加载，同次编译按来源去重，运行期只读取不可变 DataPlan，不在 INITIAL 或 lazy 路径执行文件 I/O。首版不引入跨编译 Plan 缓存或 mtime/size 元数据；后续与常量数值字面量编辑后的 Plan 复用共同设计。

每个阶段独立完成专项测试、可重复 profile、Release 后 Debug 全量回归和自我审核，再等待评审。任何阶段都不提前创建后续空壳节点或兼容旁路。

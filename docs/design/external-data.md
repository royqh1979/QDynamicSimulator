# 外部数据与 GET DATA 协议设计

状态：E1 GET DATA 查询、E2 CSV/TAB/TXT DIRECT 加载、E3 DAT 导入 API 和 E4 DIRECT 多维数组映射已实现；数组 AT TIME/BETWEEN TIMES 查询已实现。DAT 暂无 UI，其它数组统计查询、VDF/VDFX 和 Excel 不在当前实现范围。本文是 [Data 与 NA 目标设计](data-and-na.md) 阶段 E 的展开；外部加载、Data 查询和字符串参数分开推进，不作为一个大功能同时修改。

## 1. 范围与依据

覆盖：

1. 已有 DataSeries 的 `GET DATA AT TIME/BETWEEN TIMES` 和统计查询。
2. `GET DIRECT DATA` 的编译期 delimited text 加载，首批必须支持 CSV、TAB 和 TXT；当前明确不支持 `.xls/.xlsx`，不引入 Excel 解析或写入依赖。
3. Vensim `.dat` 的标量时间序列导入 API，使用独立 DatReader 生成 DataSeries；本阶段不提供 UI 接口。
4. `GET VDF DATA` 的协议识别和明确的不支持诊断；不实现非公开 VDF/VDFX 二进制格式。
4. 上述功能所需的路径、来源、取消、诊断、持久化和编译期字符串字面量协议。

暂不覆盖 GET VDF/DIRECT CONSTANTS、LOOKUPS、SUBSCRIPT、GET XLS DATA、TIME BASE、间接 `?Tag` 文件引用和 String Variable。这些不是实现 DATA 后自然免费获得的能力，必须分别审查返回值和参数协议。

依据为公开在线函数文档：

- [GET DATA AT TIME](https://www.vensim.com/documentation/fn_get_data_at_time.html)、[GET DATA BETWEEN TIMES](https://www.vensim.com/documentation/fn_get_data_between_times.html)；
- [GET DATA FIRST TIME](https://www.vensim.com/documentation/fn_get_data_first_time.html)、[LAST TIME](https://www.vensim.com/documentation/fn_get_data_last_time.html)、[TOTAL POINTS](https://www.vensim.com/documentation/fn_get_data_total_points.html)；
- [GET DATA MIN](https://www.vensim.com/documentation/fn_get_data_min.html)、[MAX](https://www.vensim.com/documentation/fn_get_data_max.html)、[MEAN](https://www.vensim.com/documentation/fn_get_data_mean.html)、[MEDIAN](https://www.vensim.com/documentation/fn_get_data_median.html)、[STDV](https://www.vensim.com/documentation/fn_get_data_stdv.html)；
- [GET VDF DATA](https://www.vensim.com/documentation/fn_get_vdf_data.html)、[GET DIRECT DATA](https://www.vensim.com/documentation/fn_get_direct_data.html)。

这些函数在当前 PLE 版本中不可用，也没有相应数值输出文件。语法和场景说明不能凭空充当数值黄金结果。MEDIAN 页面正文误写为 “mean”，其实现必须以中位数语义为准，并用独立序列验证；不能照抄该正文。

## 2. 编译期一次性加载，不做运行期 I/O

### 2.1 流水线位置

```text
Document + ExternalDataLoadContext
  ↓
qds-io ExternalDataLoader
  ├─ 识别整个 Data 方程上的外部取数调用
  ├─ 解析路径、读取文件、校验并生成原始 DataSeries
  └─ 同次编译内按来源去重
  ↓
qds-core compileSimulation(document, revision, externalSeries)
  ↓
DataCompiler
  ├─ 把已加载序列作为对应外部 Data 的终端输入
  ├─ 计算其它原始/派生 Data
  └─ 建立 Data-only DAG 并诊断错误
  ↓
MacroExpander → ExpandedFormulaOptimizer
  ↓
DataPlan 登记 → Simulation Binder → DependencyAnalyzer → ExecutionScheduler
  ↓
不可变 SimulationPlan
  ↓
Run 初始化及 Euler/RK4：只读取 DataPlan，不访问外部文件
```

外部加载位于 DataCompiler 之前，因为派生 Data 必须消费已经确定的原始序列。它不在 `INITIAL` 中求值，也不 lazy load：

- `INITIAL` 是普通仿真初始化协议，无法向之前的 DataCompiler 提供输入。
- lazy load 会让不同变量、时间点或 RK 阶段触发 I/O，可能重复读取，甚至让同一 Run 读到不同文件版本。
- `GET DATA ...` 只查询 Plan 中已经存在的不可变序列，不是文件加载入口。
- 文件 Reader 属于 `qds-io`，Core 不得反向依赖 IO。IO 编排入口先得到 `QHash<EntityId, DataSeries>`，再以只读参数调用 Core `compileSimulation`；没有外部序列供应时，外部 Data 方程必须诊断，不能按普通派生公式执行。
- 当前编译在 SimulationController 调用线程同步完成，Worker 只执行 Run。首版保持该生命周期，不虚构编译 Worker 或另一套异步资源任务。

### 2.2 所有权与单一事实

```text
Document
└─ DataVariable::formula       外部来源定义，保留原始参数和 SourceSpan

ExternalDataLoader 编译工作集
└─ 来源 → LoadResult           仅本次编译去重，编译结束即释放

DataCompiler / SimulationPlan
└─ 最终不可变 DataSeries       外部原始序列或派生结果的唯一执行事实

SimulationRun
├─ ValueArena 中当前采样值
└─ 输出历史                    不回写 DataSeries
```

外部 Data 的公式是来源定义，加载结果不是 Document 中第二个可写数据源。不得同时保留“生效的外部公式”和“可独立编辑的 rawSeries”而形成双写状态。普通手工原始 Data 仍只使用 rawSeries；未来若提供“导入为快照”操作，应明确转换为普通原始 Data，外部公式不再生效。

Plan 取得最终序列后，加载器和文件句柄即可释放。多个 Run 只读共享同一 Plan 的序列；当前编辑 Document 的后续变化不影响旧 Plan 或历史 Run。

### 2.3 与 Lookup 和 UI 导入共享格式读取

DATA 与 LOOKUPS 的外部文件读取不得形成平行实现。官方 DIRECT 样例对两者使用完全相同的文件、时间行/列和起始单元格。共享层次为：

```text
路径解析 / 编码 / 取消 / 诊断
  ↓
Delimited Text Reader / Dat Reader
  ↓
中立的表格或数据集表示
  ↓
行列、单元格和区域定位
  ↓
DataSeries 转换             LookupDefinition 转换
时间、NA、数组校验          X–Y 断点和顺序校验
```

- 格式 Reader 不认识 DataVariable、Lookup、DocumentController 或 SimulationPlan。
- DATA 与 LOOKUPS 只在目标转换和语义校验上分叉，不复制文件解码和区域定位。
- UI 导入是一次明确的模型编辑：调用同一 Reader/转换器，成功后通过 DocumentController 写回 LookupDefinition 或 DataSeries，参与撤销/重做、simulationRevision 和 QDS 持久化。之后编译与运行不再访问来源文件。
- 编译期 GET 函数调用同一 Reader/转换器，但结果只进入 Plan，不写回 Document。
- Reader 不拥有全局缓存；UI 导入只读一次，编译加载在同次编译内去重。
- 读取复用不自动带来写入支持。外部格式 writer 按实际需求单独评审，尤其不能假定 VDFX 写出天然可用。

## 3. 编译、重载与 Plan 复用边界

首版保持当前行为：**每次执行 Simulation 都重新编译，因此每次编译加载一次外部文件，不跨编译缓存，不保存 mtime/size，也不做 Plan 复用判断。**

“重新加载外部数据”就是显式发起一次新编译，不修改 Document、不推进或伪造 `simulationRevision`，也不改变历史 Run。同一编译内，同一规范化来源只读取和解析一次；相同文件的不同选择器可以共享文件字节/解析文档，但分别生成 DataSeries。

后续若引入 Plan 复用，外部依赖失效检查与“仅修改常数字面量公式时复用 Plan”作为一个独立功能共同设计，不在首版提前保存半套元数据。届时至少需要：

- Document simulationRevision 与编译选项；
- 规范化来源路径及上次存在性；
- size、mtime 或经评审的内容哈希；
- 字符串参数、相对路径基准和其它影响来源解析的输入。

mtime + size 只是快速启发式判断，不能发现所有同大小且保留时间的修改。若要求严格自动发现变化，就必须重新读取内容并计算哈希；不能用元数据宣称绝对正确。正在执行或已完成的 Run 永远不因这些检查而隐式重载。

## 4. 来源、路径与取消

### 4.1 ExternalDataLoadContext

编译入口显式接收加载上下文，至少包含：

```text
baseDirectory       当前模型所在目录
cancellation        现有 Worker 取消检查通道
```

路径规则：

1. QDS/MDL 中保留用户写入的原始文件字符串，不把机器专有绝对路径回写到相对来源中。
2. 相对路径只相对当前模型文件所在目录解析，不隐式使用进程当前工作目录。
3. 未保存的新模型没有模型目录；调用方必须提供明确的 baseDirectory，否则给出诊断，不能猜测。
4. 绝对路径可用于加载，但仍是原始来源的一部分；Save As 不隐式重写来源字符串。
5. 加载时使用规范化绝对路径作为同次编译的身份。是否存在、无法规范化或路径越权等错误必须可诊断；首版不把模型目录伪装成文件系统沙箱。

### 4.2 取消

取消是编译结果的一种终止状态，不是“空数据”：

- 打开文件前、读取后以及逐行/逐记录解析循环中定期检查；
- 取消后停止后续文件加载和派生 Data 编译，不发布部分 Plan；
- 不把取消写成 missing file、NA 序列或普通格式错误；
- 已发布 Plan 和历史 Run 不受取消的新编译影响。

首版同步加载仍通过显式取消回调支持取消；长文件解析必须响应调用方请求。现有 UI 的 Cancel 只覆盖 Worker Run，同步编译期间没有事件循环可处理点击，本阶段不宣称已经支持 UI 编译取消。若需该交互，应另立“编译移入 Worker”的线程生命周期重构。

## 5. 编译期字符串协议

`GET VDF DATA` 和 `GET DIRECT DATA` 的文件名、变量名、工作表、时间行列和单元格参数不是数值表达式。现有 `Value = variant<double, ArrayValue>` 不适合承载这些配置。

建议新增且仅新增源码 AST 节点：

```text
FormulaNodeKind::StringLiteral
StringLiteralNode
├─ value: QString
└─ SourceSpan
```

这是需要评审的新 FormulaNodeKind，不得用 ReferenceNode、NumberNode 或 double 冒充字符串。边界如下：

- StringLiteral 只允许出现在经审计的外部函数参数位置；用于普通算术、赋值或其它函数时给出明确编译诊断。
- 不为它增加运行期 Value 分支，不让字符串进入 ValueArena、ExecutionStack 或 Run 历史。
- 外部加载完成后，StringLiteral 不进入绑定执行 AST。
- VDF 的 file/varname 和 DIRECT 的四个参数首版只接受字符串字面量；String Variable 尚未设计，遇到时明确拒绝。
- VDF 的 start/slope 按官方要求只接受数值字面量，不接受变量或表达式。
- 单引号内容、转义和 MDL/QDS 往返必须与现有解析器整体实现，不能靠预处理后丢失 SourceSpan。

该协议只满足当前编译期配置参数，不顺势创建通用字符串变量系统。

## 6. 已有 Data 的 GET DATA 查询

### 6.1 首参不是普通数值参数

普通 Data 引用会按当前阶段 time 采样；GET DATA 的首参却需要整个 DataSeries。不能先求值首参再查询，否则会丢失时间轴。

绑定时识别这类 FunctionId，生成独立 `DataQueryNode`（BoundCallNode 子类），不新增 FormulaNodeKind：

```text
DataQueryNode
├─ operation: FunctionId
├─ dataIndex: 可选 DataPlan 下标
├─ dataDimensions/dataShape：输入 Data 布局，标量均为空
└─ numericArguments: 除 datavar 外的普通绑定数值参数
```

- 首参必须是语法上的变量引用；任意表达式不作为“Data 变量”接受。
- 引用 Data 时绑定 DataPlan 下标；引用非 Data 时保留“无有效 Data”结果，运行返回 NA，不读取其当前 Value。
- 其它参数只求值一次，继续走普通标量求值和 NA 检查。
- DataQueryNode 无状态、无文件 I/O，不进入 Delay/CachedValue/IntegratedState 分类，也不标记为可随意内联的纯数值公式。
- FunctionSignature 只保留所有内置函数共有的签名信息；按 FunctionId 建立 Data 查询绑定/执行分派，不把首参专用字段塞进所有函数共享的签名。

### 6.2 查询语义

所有查询读取 DataCompiler 完成后的序列，因此原始和派生 Data 使用同一入口；这里不重新执行 Data 方程。

| 函数 | 协议 |
| --- | --- |
| GET DATA AT TIME(data,time) | 只接受精确原始点，不插值；无精确有效点返回 NA。`time=:NA:` 返回第一个有效值；完全无有效值返回 NA。 |
| GET DATA BETWEEN TIMES(data,time,mode) | mode 0 线性插值、1 取后值、-1 取前值；早于首个或晚于末个有效点返回 NA，不做普通 Data 引用的端点保持。无有效数据返回 NA。 |
| GET DATA FIRST TIME(data) | 第一个有效样本时间；无有效样本或非 Data 返回 NA。 |
| GET DATA LAST TIME(data) | 最后一个有效样本时间；无有效样本或非 Data 返回 NA。 |
| GET DATA MIN/MAX/MEAN/MEDIAN(data,start,end) | 对闭区间内有效样本计算；无有效样本或非 Data 返回 NA。MEDIAN 对偶数个样本取中间两值平均。 |
| GET DATA STDV(data,start,end) | 少于两个有效样本返回 NA；少于两个即 NA 的官方边界对应样本标准差，分母为 `n-1`。 |
| GET DATA TOTAL POINTS(data) | 统计有效样本点，不把显式 NA 样本算作有效点；Data 但无有效样本返回 0，非 Data 返回 NA。 |

`start > end`、NA/非有限 start/end 按无有效样本返回 NA，不静默交换区间。mode 只接受精确的 -1/0/1，其它值给出运行期诊断，不取整或选择近似模式。数值参数为数组时明确报错。

首版优先完成官方样例覆盖的标量 Data。AT TIME/BETWEEN TIMES 已支持数组 Data，返回输入 Data 的维度和形状；无有效结果时由绑定的输入布局构造全 NA ArrayValue，不走通用标量 NA 广播。BETWEEN 对部分 NA 数组逐元素寻找有效锚点，但范围外仍返回 NA，不沿用普通 Data 引用的端点保持。空数组序列也通过绑定布局返回全 NA 数组。FIRST/LAST/TOTAL 和 MIN/MAX/MEAN/MEDIAN/STDV 的数组结果及下标选择语义尚无足够外部证据，继续明确拒绝，不把整个数组首元素或所有元素混为一个标量。

官方建议把这些较慢查询放在 `INITIAL` 中，但首版不因此禁止动态使用，也不增加隐式缓存；每次实际调用按序列二分或区间扫描执行。只有 profile 证明有必要，才另立优化设计。

## 7. GET VDF DATA 暂不支持

VDF/VDFX 是非公开二进制格式，当前不实现读取或写入。格式审计可参考固定提交的 [Simlin 资料](https://github.com/bpowers/simlin/tree/b85fb43824af0542226b33752327fdfa41fa6fd1)；该参考不构成生产依赖。

编译器可以识别函数签名和参数形式，但加载阶段必须返回明确的 `unsupported-vdf-data` 诊断，不生成空序列冒充成功，也不进入运行期。VDF 的空文件名、缺失文件 NA、时间映射和数组规则均不在当前实现中宣称支持。

## 8. GET DIRECT DATA 文本协议

仅允许作为 Data `:=` 后的整个方程：

```text
data := GET DIRECT DATA('file', 'tab', 'time row or col', 'cell')
```

首版文本边界：

1. 默认 TAB；`.csv` 默认逗号；第二参数可显式指定一个分隔字符。Excel 语义中的工作表名不套用到文本。
2. `time row or col` 为从 1 开始的行号字符串或从 A 开始的列字母；时间横向时读取该行的其它列，时间纵向时读取该列的其它行。
3. `cell` 为首个数据值位置。Time 横向时从该单元格按列读取时间序列，并在另一方向按行读取后续下标元素；Time 纵向时按行读取时间序列，并按列读取后续下标元素。
4. 数组元素数由 DataVariable 的维度定义决定，按声明下标顺序以行主序展开，最右维变化最快。官方 `sales[round,shape]` 示例依次读取 round/small、round/med、round/large、square/small、square/med、square/large；多出来的文件行/列不读取，缺失位置按空单元格形成对应元素的 NA。
5. 时间轴忽略空白或非数值单元格；有效时间上的空数据值形成 NA 样本。数组只把该单元格标记为 NA，不丢弃同时间的其它有效元素。非法单元格引用、无效时间轴和重复时间必须诊断。
6. 保留来源时间顺序，要求有效时间有限且严格递增；无序或重复时间直接诊断，不排序后掩盖重复或错位。
7. UTF-8/BOM、带引号字段、转义引号、换行和数值 locale 必须由完整 delimited-text reader 处理；不能用 `QString::split()` 假装完整 CSV。
8. 文件缺失、无法读取或格式错误均给出包含原始来源和 Data owner 的诊断。官方未规定 DIRECT 缺失文件返回 NA，因此不套用 VDF 的缺失文件规则。

`?Tag` 间接引用和 String Variable 暂不支持，遇到时明确诊断。`.xls/.xlsx` 当前不在支持范围内，必须直接给出不支持格式诊断，不得按文本尝试解析、静默增加第三方库或启动外部 Excel 进程。

## 9. DAT 时间序列导入

DAT 使用独立 `DatReader`，不套用到 DIRECT 的 `time row or col` 和 `cell` 参数。本阶段只提供 IO 导入 API，不增加菜单、按钮或对话框。调用方取得按规范名索引的 DataSeries 后，使用现有 `Document::setRawSeries()` 写入选定目标；撤销/重做由未来调用方通过 DocumentController 编辑命令提供。写入后由 QDS 保存实际内容，后续编译与 Run 不再读取来源文件。

首版标量协议：

- 变量名单独占一行，后续每行是 `time value` 两个数值；变量名后的 `/` 开头为注释，数值行首个有效数值之后允许注释。
- 相同变量的多个块按来源顺序合并，再统一校验时间；同一时间的冲突值明确诊断，不静默覆盖。
- 支持关系形式 `variable | time value`，与普通两列形式共用数值和 DataSeries 校验。
- 首版只接受不含下标的标量变量；数组、子范围和按元素映射明确拒绝。
- 暂不支持 `<TIME BASE>` 或其它时间基映射；出现时明确拒绝，不按模型时间直接猜测。
- 文件级或变量级 Time Base、非法数值、空变量名、缺失数值和非递增/重复时间均给出可定位诊断。
- DAT 导入是调用方显式执行的操作，不进入 ExternalDataLoader 编译缓存；格式 Reader 和 DataSeries 转换仍与编译期文本加载共享基础设施。

## 10. 持久化与互操作

- QDS 保存 Data 类型、原始外部公式及其字符串/数值参数、取数模式和模型布局；首版不保存已加载序列作为第二份权威数据。
- 重新打开 QDS 后，只有新编译才访问外部文件；打开模型本身不触发隐式 I/O。
- MDL 保留整个 Data 方程和 `:INTERPOLATE:` 等取数关键字；不能因外部加载成功就把公式改写成普通派生表达式。
- 手工原始 Data 仍保存 rawSeries。若未来提供来源快照，其权威性和重载转换必须另行设计。
- 含 Data 的 XMILE 导出继续明确拒绝或按已审核的信息丢失协议处理；不得把外部来源静默导成普通 aux。

## 11. 分阶段实施与验收

### E1：GET DATA 查询

独立实现 DataQueryNode、标量原始/派生 Data 查询和统计，不触碰文件加载或字符串 AST。

测试覆盖：精确点、缺失点、NA time、三种 between mode、范围外、空/全 NA、区间边界、偶数/奇数 median、单点 stdv、非 Data、错误参数、原始与派生 Data、INITIAL 与动态调用、多个 Run 隔离。

Profile：区分序列定位、区间扫描和统计计算，记录调用次数、分配与 checksum；与普通 Data 采样、基础标量/数组 INTEG 对照，不通过隐藏全局缓存美化结果。

### E2：字符串字面量、加载框架与 DIRECT DATA 文本

实现 StringLiteralNode、IO 加载编排和 delimited-text reader，覆盖横/纵时间轴、相对/绝对路径、未保存模型、TAB/CSV/显式分隔符、引号、空值、非法单元格、非数值时间、错误编码、同文件去重、取消、QDS/MDL 往返和 Plan/Run 隔离。VDF 函数只验证明确的不支持诊断。

Profile 记录每文件读取/解析次数、DataCompiler 耗时、同来源去重效果和 Run 阶段零文件 I/O，并测量逐行取消开销；取消路径不得留下部分 Plan。

### E3：DAT 导入 API

实现独立 DatReader 和 DataSeries 结果，不增加 UI。覆盖普通两列、关系形式、重复变量、注释、非法数值、Time Base/数组拒绝、写入现有 DataVariable 和 QDS 往返。Profile 记录文件读取、块合并和 DataSeries 校验次数；导入后运行阶段零文件 I/O。

### E4：数组映射

已实现 DIRECT 多维数组的行主序映射、横纵时间轴、部分元素 NA 和逐元素 Data 采样；Core 校验外部序列与 owner 的精确布局。数组 GET DATA 查询仍未审计并继续明确拒绝。`.xls/.xlsx` 和 VDF/VDFX 不属于当前计划；未来若确有需求，再分别评审格式、依赖、错误和性能。

每个阶段完成后必须执行专项测试、可重复 Release profile、Release 后 Debug 全量回归和自我审核，然后停止等待评审；不提前创建后续阶段的空壳节点或兼容旁路。

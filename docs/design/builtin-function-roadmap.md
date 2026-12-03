# 内置函数推进计划

## 1. 范围与审计口径

本文是当前功能计划，不进入 history。审计依据为当前 `Function.cpp` 注册表、实际仿真限制、XMILE 1.1 第 3.5/3.7 节、公开函数文档和固定 SDXorg 模型。

“已实现”必须同时满足签名、编译绑定、实际求值和参考结果验证；仅可解析或存在 FunctionId 不算实现。Vensim 扩展函数数量很多，以下列出当前已识别缺口，不声称这是完整函数全集。

当前已经实现并验证：基础数学与逻辑、IF、TIME/DT/STARTTIME/STOPTIME、STEP/PULSE/PULSE TRAIN/RAMP、RANDOM/NORMAL/LOGNORMAL/POISSON/EXPRND、LookupDefinition、SUM/MEAN/STDDEV/SIZE/RANK、常见 DELAY/SMOOTH 及 Fixed/DELAYP、INITIAL/REINITIAL/SAMPLE IF TRUE/PREVIOUS、INTEG/FORCST/TREND，以及宏静态展开。

## 2. 当前缺口清单

### 2.1 已部分支持但仍有边界

| 功能 | 当前缺口 | 状态/缓存性质 |
| --- | --- | --- |
| PREVIOUS(SELF) | SELF 当前在仿真中统一拒绝 | 需要自反馈依赖断环；不是增加一个普通变量引用即可 |
| SIZE(SELF) | 同样被 SELF 拒绝 | 应读取当前数组目标自身形状，不需要历史缓存 |
| REINITIAL | 当前没有 resumed run，因而与 INITIAL 无差异 | 需要恢复运行协议，不能靠新增状态槽伪造差异 |
| XMILE PULSE 两/三参数形式 | 已实现标准 magnitude/first/interval；Vensim 两参数形式由 MDL 映射为 vensim_pulse | 不需要状态槽；使用测试输入时间/DT，PySD 参考已验证 |
| 数组函数作用于容器 | 当前只覆盖普通 ArrayValue | Lookup、Queue、Conveyor 的容器下标和归约随对应容器实现 |

### 2.2 无状态数学、Lookup 与向量函数

已识别未实现项：

- 数学/数值：POWER 与 ^ 共用整数/非整数指数协议；MODULO 按 A-QUANTUM，独立于 %。COSH/SINH/TANH、GAMMA LN、INTEGER、QUANTUM、ELMCOUNT、PROD、VMAX、VMIN 已实现并通过独立参考验证。
- Lookup 调用：WITH LOOKUP、LOOKUP AREA、LOOKUP BACKWARD、LOOKUP FORWARD、LOOKUP EXTRAPOLATE 已实现；LOOKUP INVERT、LOOKUP SLOPE 及其 NA/外推边界待 Data/NA 协议。
- 向量：VECTOR ELM MAP、VECTOR LOOKUP mode 0–4、7、VECTOR SELECT、VECTOR SORT ORDER、VECTOR RANK、VECTOR REORDER 已实现；VECTOR LOOKUP 的 mode 5、6、8、9 因 `:NA:` 协议移入 Data 阶段。
- 矩阵：INVERT MATRIX 已实现，使用带部分主元的 Gauss–Jordan 求逆，支持末两维批量方阵；属于纯计算，不引入 Run 状态。
- 分配与市场：ALLOCATE BY PRIORITY、ALLOCATE AVAILABLE 的连续 profile、ALLOC P、MARKETP、DEMAND AT PRICE、SUPPLY AT PRICE 已实现。ALLOCATE AVAILABLE 的 `ptype+10` 整数变体待协议确认。

这些通常不需要 CachedValue、Delay 或历史状态。`inlineSafe` 只能在结果完全由当前参数和不可变定义决定时设置；外部 Data、时间、随机和状态函数不得因加入注册表而自动标记。

### 2.3 独立状态与副作用函数

| 函数/类别 | 需要的状态或协议 | 明确不能复用的类别 |
| --- | --- | --- |
| ACTIVE INITIAL | 初始化公式与运行期公式不同，初始化环处理、比较和诊断 | 已实现普通初始化/运行期协议；active eq + Delay 反馈的当前拒绝经审计属于漏判，纳入统一状态依赖重构 |
| SINTEG | 带上下限、量化、阈值和 NA 参数的积分状态 | 可复用 IntegratedState 积分内核，但不能当普通 INTEG 忽略参数 |
| DERIVN | N 阶数值导数需要相应历史输入、初始化和 RK 阶段规则 | 当前 CachedValue 单值槽不足；不能直接冒充普通 Delay |
| SHIFT IF TRUE | 已实现 Stock/INTEG 最右维移动、条件与 accum、完整 DT 提交和历史 COW | 独立 ArrayShift；宏首参数使用可写别名，重复写目标与越界明确诊断 |
| DELAY MATERIAL / DELAY INFORMATION | 各自的物料/信息历史与可变延迟协议 | 先审计能否扩展现有 DelayPlan，不因名称含 DELAY 就直接复用 Fixed/N |
| DELAY PROFILE | 按 Lookup 分布形成延迟输出，需要分布、历史与初始化 | 可在同一 Delay 协议上扩展，但不能伪造为固定延迟 |
| DELAY BATCH / DELAY CONVEYOR | 均已实现：批次在制/backlog、传送带连续 Level、泄漏和整步/阶段推进 | 分别属于 QueueState/Conveyor，不是普通 Delay N |
| DEPRECIATE BY SCHEDULE / STRAIGHTLINE | 已实现 [财期折旧](depreciation.md)：独立年龄层资产、财期累计、fs 偏移、数组/宏和整步滚动 | 不复用 NPV 单累计量或普通纯函数 |
| NPV / NPVE | 已实现离散现金流和折现因子递推，复用 IntegratedStateNode 但不调用通用积分器 | accum 与 df 完整 DT 更新，当前输出保留 stream/factor 依赖 |
| INTERNAL RATE OF RETURN | 已实现 [财期现金流历史与 NPV 求根](internal-rate-of-return.md)，含 NA、数组、宏和 RK 缓存 | 不检测多根，不是普通纯函数 |
| QUEUE FIFO / QUEUE FIFO ATTRIB | 队列内容、年龄、属性、初始分布和输入/输出推进 | 独立 QueueState |
| QUEUE AGE/ATTRIB 查询 | 读取队列年龄、属性、范围、均值、最老项和数量 | 查询必须读取同一 Run 的队列状态，不另建缓存副本 |

### 2.4 Data、缺失值与外部资源

以下功能依赖尚未完成的 Data/NA/外部输入协议，不能先做成普通数值函数：

- X IF MISSING：已实现 Data 叶节点替换、全缺失 NA 和单引用原序列保留，不作为普通 IF 使用。
- LOOKUP INVERT、LOOKUP SLOPE：已实现首个反解、分段/顶点斜率、三种域外 mode 和 `:NA:`，见 [Lookup 设计](lookup.md)。
- TIME SHIFT、CUMULATE/CUMULATEF：已实现 DataSeries 变换，属于 DataCompiler，不是 PREVIOUS/Delay。
- GET DATA AT TIME/BETWEEN TIMES 和 FIRST/LAST/TOTAL POINTS、MIN/MAX/MEAN/MEDIAN/STDV：标量原始/派生 Data 查询已实现；数组语义另行审计。
- GET DIRECT DATA：标量 CSV/TAB/TXT 编译期加载已实现，含完整 CSV、路径、取消、去重和 Plan/Run 隔离；数组另行审计，DAT 使用独立导入 API 而非 DIRECT 参数。
- GET VDF DATA 与非公开 VDF/VDFX 格式明确不支持；GET DIRECT/VDF/XLS CONSTANTS/LOOKUPS/SUBSCRIPT、GET TIME VALUE 仍需独立协议；XLS/XLSX 当前明确不支持。
- TIME BASE 与 datetime 函数：需要日期时间映射及值类型审查，不能默认都是当前 double 公式。
- GAME：需要 Gaming/交互输入会话，不是普通无状态函数。
- MESSAGE：需要 Run 诊断/消息输出通道和调用次数规则；不是数值缓存。

### 2.5 求解器及低优先级扩展

- SIMULTANEOUS：已实现 [迭代任务组](simultaneous.md)，包含 SCC、组内固定拓扑、初始化/上一 DT 快照、收敛警告、取消及 Euler/RK4；数组、嵌套、随机和状态副作用明确拒绝。
- FIND ZERO：已实现 [向量求根](find-zero.md)，包含九参数、末维批次、Eigen 缩放 Broyden、method 0/1、宏、取消和 Euler/RK4；Jacobian 不跨 DT 复用。
- DEMAND AT PRICE 已实现。DEPRECIATE、NPV/NPVE、INTERNAL RATE OF RETURN 已移入状态/历史表；财务/市场/RC 等其它扩展按实际模型需求排期，不与核心函数混批。

### 2.6 资料不足的暂缓项

完成范围不是完整函数清单，而是官方协议足够明确、能够建立可信验证的函数。以下条目虽有函数说明页，但当前缺少可复核的具体算法或参考输出，不凭名称和示意猜测实现：

| 函数 | 暂缓原因 |
| --- | --- |
| DELAY INFORMATION | 只有保持/丢弃信息的文字原则和 SS1/SS2 示意，缺少无歧义的离散采样与初始化规则；示例正确性在官方论坛存在争议，且 Not PLE/PLE Plus、PySD 无实现。 |
| DELAY MATERIAL | 可变延迟管道的合并、missval 和提交顺序缺少可复核细节及独立参考；Not PLE/PLE Plus，不能由 DELAY N 名称直接推导。 |
| DELAY PROFILE | 虽有响应 profile 和初始增长说明，但时间网格、初始分布及 Euler/RK4 细节缺少参考实现和序列，Not PLE/PLE Plus。 |
| DERIVN | 仅定义 N 阶导数，未给出差分格式、初始化、历史深度和 RK 阶段规则，PySD 无实现。 |
| SINTEG | 量化、上下限、阈值和 NA 的组合顺序及 RK 规则资料不足，PLE/PySD 均无实现。 |

FIND ZERO、SIMULTANEOUS、财务状态、外部 Data/NA、Reality Check、GAME/MESSAGE 等属于求解器、状态或专用协议，不纳入简单纯函数批次；其实施仍需独立设计和验证，不因本批次完成而宣称支持。

## 3. 推荐推进顺序

每个条目或具有完全相同协议的小组分别完成设计、实现、完整测试、profile 和审核，不把整个清单当作一个大功能。

### 阶段 0：协议与参考输入固化

1. 为即将实施的函数记录公开官方说明、参数表、初始化/RK 规则和可入库的参考模型。
2. 核对 PySD 是否支持；不支持时使用 Vensim 输出或明确协议黄金结果，不伪造外部验证。
3. 在注册表中明确签名、FunctionStateKind 和 inlineSafe；不提前增加空壳 NodeType。
4. 固定 SDXorg `active_initial`、`active_initial_circular`、`vector_select`、`vector_order`、`with_lookup`、`allocate_by_priority`、`elm_count` 等可用场景。

### 阶段 1：无状态和现有 Lookup/Array 协议

优先完成不需要新状态的缺口：

1. ~~XMILE PULSE 可选第三参数及与 Vensim 两参数形式的语义边界~~：已完成，含 PySD、Vensim、数组和导出回归。
2. ~~COSH/SINH/TANH~~、~~GAMMA LN~~、~~INTEGER/QUANTUM~~、~~ELMCOUNT/PROD/VMAX/VMIN~~、~~POWER/MODULO/SUPPLY AT PRICE~~ 已完成；后续为 Lookup 与向量函数。
3. ~~WITH LOOKUP、LOOKUP AREA/BACKWARD/FORWARD/EXTRAPOLATE~~ 已完成；INVERT/SLOPE 因 `:NA:` 域外语义移入 Data 阶段。
4. ~~VECTOR ELM MAP、VECTOR LOOKUP mode 0–4、7 和 VECTOR SELECT~~ 已完成；其余 Lookup 模式需要 `:NA:`。VECTOR SELECT 当前执行整个第二参数，尚未实现官方逐元素惰性求值和基于选择值的细粒度因果过滤。
5. ~~VECTOR SORT ORDER、VECTOR RANK、VECTOR REORDER~~ 已完成；按最后一维分批，重复值使用稳定索引顺序，输入保持不变。
6. ~~INVERT MATRIX~~ 已完成；后续为纯分配、财务与市场函数。

每项覆盖标量/数组、错误参数、边界、引用结果和编译/运行 profile。向量排序还需覆盖维度名、重复值、次级顺序和输入不变性。

### 阶段 2：已有执行框架中的独立状态协议

按协议分别实施，不合并为“状态函数一批”：

1. ~~ACTIVE INITIAL：初始化/运行期分阶段~~ 普通模型已完成；IF 依赖不同仍拒绝。active/Delay 反馈的当前拒绝经完整参考序列复审属于漏判，按 [状态函数依赖审计与静态执行图设计](stateful-dependencies.md) 统一迁移。
2. SINTEG：暂缓。常用度低且 PLE/PySD 均无实现，量化舍入、限制组合顺序和 RK 阶段细节资料不足，待协议证据补齐后实施。
3. PREVIOUS(SELF) 与 SIZE(SELF)：明确当前变量自引用断环，不扩大其它 SELF 用法。
4. DERIVN：历史深度、初始化、N 阶导数和 RK 提交规则。
5. DELAY MATERIAL、DELAY INFORMATION、DELAY PROFILE：先审查 Delay 协议兼容性，再逐项实施。
6. REINITIAL 的 resumed run 差异，等待恢复运行协议一并设计。

### 阶段 3：显式副作用与离散状态

1. ~~SHIFT IF TRUE 使用独立 ArrayShift 设计~~ 已完成 Stock/INTEG、多维、宏可写别名和完整 DT 提交，Euler/RK4 中间阶段不重复移动，历史 COW 和持久化回归通过。
2. ~~先建立 QueueState 和队列查询~~ 已完成 QUEUE FIFO、AGE AVERAGE/OLDEST/IN RANGE、开放 `:NA:` 边界、数组和整步提交；DELAY CONVEYOR 已实现连续 Level 与泄漏；DELAY BATCH 已实现单批次在制/backlog、时变参数和实际步事件提交。
3. 队列、传送带和 Lookup 的容器下标/归约随对应容器实现，不用 ArrayValue 首元素代替。

### 阶段 4：Data 与外部资源前置

按 [Data 与 NA 目标设计](data-and-na.md)，NA 基础、DataVariable、原始序列和派生 Data 已完成。后续先审计 NA 相关现有函数，再推进外部 GET、TIME BASE/datetime。GAME/MESSAGE 分别需要交互和诊断输出协议，不因注册成功就视为可运行。

### 阶段 5：专用求解器和扩展库

SIMULTANEOUS、FIND ZERO、财务、市场及其它扩展按真实模型需求单独立项。求解器的自引用、工作区、跨 DT 缓存和失败语义必须先审核，不能为复用现有 AST 而强行塞进普通 BuiltinCall。

## 4. 状态与缓存审查门禁

每个函数实施前必须回答：

1. 结果是否只由当前参数决定？是否读取 TIME、随机流、外部资源或可变 Lookup？
2. 是否需要上一 DT、多个历史输入、积分状态、队列内容或仅有初始化/运行期公式差异？
3. 状态属于调用点、原始变量、数组元素还是整个 Run？宏展开后是否仍有独立实例？
4. Euler/RK4 中间阶段允许更新吗？完整 DT 何时提交？条件未触达时如何处理？
5. 编译期 Plan 与运行期 Run 各保存什么？是否存在跨 Run 可变共享？
6. 是否修改输入变量或输出外部消息？若有，就不能按普通只读函数处理。
7. 可否复用现有协议而不改变其不变量？不能复用时才设计新 NodeType，并先通知和评审。

不得把“有状态”简单等同于 CachedValue，也不得为所有函数建立统一历史容器。

## 5. 验证与性能要求

- 每个功能具有正常、边界、错误、数组、宏、Euler/RK4 和持久化适用测试。
- 与 Vensim 比较时对齐积分方法、DT、SAVEPER、初始化及测试输入冻结；PySD 不支持时明确记录。
- 状态函数额外验证条件未触达、RK 中间阶段、完整步提交、多个 Run 隔离和历史 Run 不变。
- 每个功能提供可重复 Release profile，检查重复参数求值、历史复制、容器分配和不必要状态推进；不只记录总耗时。
- 完成后执行 Release 后 Debug 的 all-test-targets 和 CTest；修改 XMILE 导入时显式开启完整 corpus。
- 未经当前功能审核不自动进入下一项，不提交、合并或推送。

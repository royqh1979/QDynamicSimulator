# 仿真引擎设计

## 1. 状态与范围

状态：SimulationSettings、标量编译、同步 Euler/RK4、不可变 Run 与取消/失败处理已实现并通过验证；结果界面处于设计阶段。

本文定义从现有 Document、Formula 和 EvaluationContext 到可运行模型的边界。功能阶段计划只记录在本文，不进入 `docs/history/`；实际演进由 git log 记录。

首个可运行闭环只包含：

- 标量 Stock、Flow、Variable；常量与辅助计算共用 Variable，由公式区分；
- 当前已经实现的纯数学、时间、条件和宏公式；
- Euler 与 RK4；
- 起止时间、DT、结果保存间隔；
- 独立运行结果、诊断、取消及性能 profile。

基本数组执行已实现，支持 Apply-to-All、显式元素、Stock/Flow/Variable、Euler/RK4 和独立 arraySeries；Lookup、随机函数、DELAY/SMOOTH 和 CachedValue 状态函数由后续阶段补齐。数组结果 UI、Data 外部输入等仍作为独立阶段，不因公式可以解析就视为已经支持。

## 2. 当前公式能力边界

`findFunctionSignature()` 只提供名称和参数个数，供语法检查使用，不代表存在求值实现。

| 类别 | 当前状态 | 仿真处理 |
| --- | --- | --- |
| 数学函数、比较/逻辑、IF、TIME/DT/STARTTIME/STOPTIME | 已可求值 | 首批复用 |
| 数组函数与数组运算 | 已可单独求值 | 首批标量引擎不自动声称支持数组 Stock |
| 表达式宏 | 编译期静态展开，含默认参数、内部变量和输出参数 | 每个调用实例展开为普通变量和公式；直接/间接自递归在编译期拒绝，状态函数复用普通状态协议 |
| INTEG/INTEGR、FORCST/FORECAST、TREND | 显式/内部积分状态已实现 | IntegratedStateNode/Plan、标量/数组、分阶段依赖和 Euler/RK4；INTEG 必须作为整个右端公式 |
| SHIFT IF TRUE | 可写 Stock/INTEG 数组移动已实现 | ArrayShiftNode/Plan、最右维起始下标、完整 DT 提交、历史 COW 和宏可写别名；重复写目标明确拒绝 |
| DELAY N/SMOOTH N、一阶/三阶别名及 DELAYP | N 阶物料延迟/信息平滑及三阶管线输出已实现 | Plan 级联 Level、可变 delayTime、离散/连续输出和 Euler/RK4；见 [N 阶延迟设计](delay-functions.md)。其它状态函数待办 |
| DELAY CONVEYOR | 连续物料延迟与泄漏已实现 | 独立 ConveyorStateNode/Plan、初始 profile、连续 Level、output/sample 分离和 Euler/RK4 |
| DELAY BATCH | 单批次离散延迟已实现 | QueueStateKind::DelayBatch、初始在制/backlog、当前参数开批、守恒脉冲和实际步事件处理；RK 中间阶段只读 |
| QUEUE FIFO、AGE AVERAGE/OLDEST/IN RANGE | 离散队列与年龄查询已实现 | 独立 QueueStateNode/Plan、初始 profile 归一化、最老先出和完整 DT 提交；开放 `:NA:` 边界、数组和宏展开 |
| STEP/PULSE/PULSE TRAIN/RAMP | 纯时间函数已实现 | 使用冻结测试输入时间/DT，支持数组广播和 Euler/RK4；见 [纯时间输入函数设计](time-functions.md) |
| RANDOM/NORMAL/LOGNORMAL/POISSON/EXPRND | 已实现 | Run 内随机流、固定种子、非零 Stream ID、标量/数组和 Euler/RK4；见 [随机函数设计](random-functions.md) |
| LOOKUP | 独立/内联 LookupDefinition 已实现 | 支持 continuous/extrapolate/discrete、标量/数组和 QDS/XMILE；其它 Lookup 函数另行实现 |
| XIDZ/ZIDZ | 安全除法已实现 | 标量/数组零分母回退、IEEE Inf/NaN 与维度广播；PySD 同模型逐时刻输出验证 |
| INITIAL/INIT、REINITIAL | 初始化缓存已实现 | CachedValueNode、逐调用点/数组元素 Run 状态槽、条件短路节点初始化补齐；REINITIAL 当前无 resumed run 差异 |
| SAMPLE IF TRUE | 条件采样缓存已实现 | 整个右端公式限制、逐元素独立状态、条件保持和 RK 阶段更新；SDXorg/PySD 同模型验证 |
| PREVIOUS | 上一 DT 缓存已实现 | 完整 DT 提交一次、RK 中间阶段不推进、首 DT 初始值和数组；XMILE 协议黄金结果验证，SELF 暂不支持 |

## 3. 模型语义

### 3.1 Stock 是唯一首批积分对象

XMILE Stock 的 `<eqn>` 表示初始值，Stock 的 inflow/outflow 与 FlowEndpoints 表示状态变化来源。内部 Stock 使用独立 `initialEquation`，不占用普通 equation；QDS 使用 `<initial>`，Vensim 的完整 INTEG 公式按端点派生。内部仿真语义为：

```text
stock(start) = evaluate(stock.initialEquation, initialContext)
stock'(t) = sum(inflow values) - sum(outflow values)
```

- 每个进入 Stock 的 Flow 对导数贡献正值，每个离开 Stock 的 Flow 贡献负值；Cloud 端不增加或减少其他 Stock。
- Stock 初值只计算一次；运行时不得把初值公式当作代数输出反复覆盖状态。
- Stock 端点形成净速率，显式 INTEG 使用自己的状态槽；二者共用数值积分内核，不得对同一状态重复积分。
- 不自动限制 Stock 非负；是否允许负值由模型公式决定。

### 3.2 其他变量

- Constant 在初始化时求值一次，运行期间保持不变。
- Auxiliary 和 Flow 在每个积分求值点按依赖顺序重新计算。
- Data 在外部时间序列语义实现前不参与首批运行。
- Connector、Cloud、Comment 没有独立数值状态；Cloud 只参与 Flow 端点关系。
- 所有宏在编译期按静态调用树展开为普通变量和公式，运行期不存在 MacroCall/Frame；展开后的变量与原变量共用同一求值器。

### 3.3 数组执行

- 数组 ModelElement 使用与标量相同的初始化/运行期拓扑顺序。Apply-to-All 和逐元素方程均按当前下标求值：Apply-to-All 遍历维度笛卡尔积并设置 `EvaluationScope.dimensions/indices/self`，显式 `ArrayElementFormula` 使用其保存的下标。公式返回整体 ArrayValue 时也按当前下标提取，不把整组值误赋给单个元素。
- SimulationPlan 从 Document 直接建立原始数组目标的 ArrayLayout，固定逻辑 dimensions/shape、行主序 strides 和元素数；不从 ExpandedVariable 复制 caller 布局。普通公式整体产生 Value，Assignment 按原始目标写入；显式元素使用预计算 strides 定位。Plan 不因此持有 Document 指针，也不存在 Canonical 物理模式。
- 每元素 INITIAL/PREVIOUS/DELAY/INTEG 状态在各 Run 内按实际 Value 建立逻辑形状，共享 Plan 不被修改。标量状态可在首个推进前广播到实际数组；形状锁定后不兼容变化明确失败，不重置已有状态。ValueArena 仍只按变量 StateSlot 分配，不按数组元素扩容。
- 数组 Stock 的每个元素是独立状态，具有独立初值、净流量和 Euler/RK4 阶段值。数组 Flow 可以返回标量或与 Stock 兼容的 ArrayValue；标量按 Stock 全部元素广播，同顺序数组直接逐元素累加，异序兼容数组使用编译期局部映射。缺少维度、维度数不同或形状不兼容时以 `incompatible-stock-flow` 失败，不按位置猜测。
- `Value=std::variant<double,ArrayValue>` 同时用于变量状态和净流量。标量保持原有逐元素一次求值路径；数组值检查形状、元素数及所有元素的有限性。数组维度或元素数溢出、非有限值和求值顺序错误均不得替换为零。
- `SimulationRun::series(nameKey)` 继续只返回标量序列，`arraySeries(nameKey)` 返回按采样时间排列的 ArrayValue；两者均返回 QVector 值，未知 nameKey、类型不符或零样本统一表现为空容器，变量存在性由 RunVariableInfo 元数据表达。Run 内部和查询结果均使用声明顺序的逻辑行主序，不需要输出转换。现有 Graph/Table/Causes Strip 因没有标量序列而跳过数组，数组结果 UI 另行设计，不把数组首元素伪装成标量曲线。
- 首批数组执行覆盖 Apply-to-All、显式元素方程、数组 Stock/Flow/Variable、标量广播、维度重排、Euler/RK4、守恒和失败前缀。展开宏的数组元素拥有独立状态。Vensim `:EXCEPT:` 混合分片、Lookup/Data 和数组图表不属于本阶段。

## 4. 仿真设置与持久化

新增不可变输入完成后的 `SimulationSettings` 值：

```text
SimulationSettings
├─ startTime：double，默认 0
├─ stopTime：double，默认 100
├─ dt：double，默认 0.25
├─ saveInterval：double，默认等于 dt
├─ integrationMethod：Euler / RK4，默认 Euler
├─ timeUnit：QString
└─ savePerTimeStep：bool，默认 false
```

设置属于模型语义，不由 DiagramView 或 Workspace 持有。Document 通过受控接口保存和修改；编辑设置的 undo/redo 与公式、名称等修改使用同一命令体系，并增加文档级变化记录，不把设置伪装成某个元素；旧 SimulationRun 不随 undo 改变。

校验规则：

- 所有时间值必须有限；`stopTime >= startTime`，`dt > 0`，`saveInterval >= dt`。`savePerTimeStep=true` 时必须满足 `saveInterval == dt`，用于区分“逐步保存”与“未启用但数值恰好相等”。
- Vensim 资料要求 TIME STEP 不大于 SAVEPER；本项目首批进一步要求 saveInterval 是 dt 的正整数倍，避免通过插值伪造未计算的输出。后续如需任意 SAVEPER，必须单独定义采样语义，不能把本项目附加限制误写成 Vensim 规则。
- 首批固定限制总步数和保存点数均不超过 10,000,000，防止非有限循环或内存耗尽；确有需求时再设计参数化上限。
- 最后不足一个 dt 的区间使用明确的短步长，确保终点恰好为 stopTime；该步的 DT 使用实际步长。
- QDS 保存全部设置，启用时写入 `save-per-time-step="true"`；MDL 的 `SAVEPER = TIME STEP` 导入为该布尔启用状态。XMILE `<sim_specs>` 映射 start/stop/dt/method/time_units，替换当前导出时硬编码的 0/100/0.25；标准没有 SAVEPER 或该布尔字段，因此 XMILE 不保存 saveInterval/savePerTimeStep，导入时令 saveInterval 等于 DT 且布尔为 false。XMILE 的 DT 缺省为 1，reciprocal=true 表示写入值是 DT 的倒数；RK2 按标准回退到 RK4，其他不支持方法必须明确报错。
- 文件缺省值使用上述默认值；非法设置导入失败且不修改原 Document。内部设置允许 stopTime==startTime，XMILE 按标准拒绝该零时长导出且不得覆盖已有文件。

## 5. 核心对象与所有权

```text
Document
└─ SimulationSettings              持久模型输入

当前 compileSimulation 流水线
└─ MacroExpander → Optimizer → SimulationBinder（Bound AST + 直接绑定事实）
   → DependencyAnalyzer（分阶段依赖） → 按需高级图细化 → 统一拓扑与 Plan 总装

无拆分节点时直接生成变量任务；含 Delay 时在统一拓扑前生成采样任务，拓扑后仅对相邻的单 Delay output/sample 执行合并。ExecutionScheduler 输出固定初始化/运行期任务顺序；反馈和不相邻任务保持拆分，合并由专门执行路径完成，不创建运行期融合容器。

各阶段按职责和数据契约独立封装；绑定保留直接引用，依赖分析不再查名，统一调度负责拓扑和环诊断。详见 [状态函数依赖审计与静态执行图设计](stateful-dependencies.md)。

SimulationCompileResult
├─ optional<SimulationPlan>        仅编译成功时存在
└─ diagnostics

SimulationPlan                    自持有展开执行模型的不可变执行描述
├─ settings / compilationRevision
├─ ExpandedModel：展开变量、原始 AST 克隆、Dimension 和 LookupDefinition
├─ literalVariables / scalarLiteralVariables：源 Document 普通 Variable 的 Literal 及其无维度标量子集
├─ compiledFormulas：模型/Stock 初值/逐元素绑定 AST
├─ initializationOrder / evaluationOrder：变量 StateSlot
├─ initializationTasks / evaluationTasks：变量求值与 Delay 输入采样固定任务
├─ Delay/CachedValue/IntegratedState 计划
└─ stockBindings：Stock ↔ 流入/流出 StateSlot

SimulationRunner
├─ const SimulationPlan &          Plan 自包含全部执行数据
└─ SimulationState                当前时间、状态和取消标志

SimulationRun                     一次运行的完整不可变记录
├─ RunId / runName / modelRevision
├─ settings / method
├─ times
├─ StateSlot → 标量时间序列 / ArrayValue 时间序列（与 Plan 变量布局一致）
├─ 完成/取消/失败状态与诊断
├─ RunVariableInfo：EntityId、displayName、nameKey、unit、kind
└─ causes：EntityId → 直接原因 EntityId 列表
```

约束：

- SimulationPlan 拥有 ExpandedModel、全部 CompiledFormula 和绑定 AST；Document 唯一持有源文本、宏定义和原始 AST，编译不修改 Document。Plan 仅可移动，内部节点和 Lookup 引用不逃逸到历史 Run。详见 [统一名称管理、宏展开与绑定 AST 设计](call-resolution.md)。
- RunId、runName、modelRevision、RunVariableInfo 和 causes 与数值结果属于同一个 SimulationRun，保证 EntityId 与运行副本元数据自洽；不再使用 NamedRun 平行保存这些字段。
- `withMetadata()` 返回补齐身份的新对象，原结果不变，禁止发布后改写元数据。RunId 是运行记录身份，不是 EntityId，也不是跨 Run 的模型元素 ID。
- 对外结果查询统一使用 nameKey：`series(nameKey)`、`arraySeries(nameKey)` 和 `causes(nameKey)`。EntityId 版本及 `RunVariableInfo::id()` 私有化，仅由 SimulationRun 完成运行副本内部映射；SimulationRunner 作为 friend 标记执行边界，不向应用层 Controller 开放 friend。
- Qt 容器利用写时复制，值拷贝不主动复制数值矩阵；Worker 和跨视图仍共享不可变对象。
- Plan 和 Run 不进入 Document，也不进入编辑器 ChangeSet。
- Document 的非字面量修改必须使旧 Plan 失效；纯数字字面量按 5.2 作为 Run 输入复用 Plan，UI 不得让旧 Plan 静默作用于新结构。
- 首批运行采用同步调用，Plan 和 Runner 的生命周期由同一调用栈保证。异步 Worker 以共享 const Request 持有完整 Plan，不需要 Document 或 raw reference 随线程存活。
- Run 完成后不可变，可由 UI 以共享 const 对象读取；运行历史不属于 QDS 模型文件，后续多 Run 持久化另行设计。

### 5.1 执行性能重构的目标不变量

固定布局与无分配遍历、普通公式引用预绑定、Stock/Flow 布局对齐及单次运行 Context 复用均已实现。对象结构与基线见 [仿真执行计划性能重构方案](../history/2026-11-28-simulation-execution-plan-done.md)：

- SimulationPlan 包含 ExpandedModel、CompiledFormula、ArrayLayout 和 Stock/Flow 对齐的完整执行描述；全部执行数据由 Plan 自持有并在编译发布后不可变。宏调用已在展开期消除，Lookup 绑定只指向 Plan 内 LookupDefinition。
- ArrayLayout 固定逻辑 dimensions/shape、行主序 strides 和元素数；FlowRatePlan 固定 Flow 方向、兼容性及异序局部映射。它们是编译结果，不是运行期可变缓存。
- 全局变量、Dimension、DimensionElement、TIME/DT/STARTTIME/STOPTIME/PI/INF 和调用在编译时转换为显式绑定节点，取代 ReferenceBinding；SELF 仿真仍明确拒绝。宏参数、内部变量和输出在展开后同样按 StateSlot 读取，不再存在宏局部 Frame 或运行时名称查找。
- 内置函数注册项直接提供 FunctionId、FunctionStateKind、simulationSupported 和 inlineSafe。运行期按 FunctionId 执行具体操作，按 CallTargetKind/FunctionStateKind 选择调用与状态协议；Optimizer 按 inlineSafe 判断函数级内联资格，不再维护 FunctionId 排除表。
- 每个 FlowRatePlan 固定 Flow、加减方向、兼容性和异序局部映射。相同维度顺序直接平铺，异序兼容时按映射累加；不兼容布局保留运行时 `incompatible-stock-flow` 和失败前缀，不改写成编译失败。
- Plan 为全部可输出模型变量分配固定 StateSlot，保留 `QHash<EntityId,StateSlot>` 仅用于编译绑定和外部身份边界；初始化/运行期顺序、BoundReferenceNode、Stock/Flow 和显式积分 owner 都保存 slot。每个 Run 的当前 DT、下一 DT、RK4 阶段及 NetRateResult 使用同布局连续 Value 容器，读写不再按 EntityId 查询。Release 依赖私有 Plan 的拓扑和失败即停止保证先写后读；Debug 以 initialized + Q_ASSERT 检查该内部不变量。
- SimulationRun 的标量/数组历史及变量元数据使用与 Plan 相同的 slot 下标，采样直接写入 `histories[slot]`，不另做 EntityId 历史表查询。StateSlot 不进入持久化、跨 Run 身份或公开结果接口；公开查询仍使用 nameKey，并在访问边界定位 slot。
- EvaluationContext 拥有 ValueArena 和 ExecutionStack，二者随单次 run() 复用，不写回 Plan、不跨 Run/Worker。ValueArena 只保存固定全局阶段区，按 Plan 变量数一次分配。ExecutionStack 只保存内置函数的直接 Value 参数并管理 entrySP，不再保存宏 Frame、ValueSlot 或输出别名；容量溢出明确报错。每次 evaluate 只更新 time、实际 DT、stateBase 和当前 target，每个变量仍清空并重设 scope。绑定 AST 不再需要运行期宏 reader 或名称引用 reader。
- ArrayValue 以共享 ArrayData 堆句柄在 ExecutionStack、变量状态和 Run 采样间传递；求值参数只读，新结果独立分配，非 const 可变访问在句柄不唯一时克隆。发布到 Run 后不再写入，SimulationRunRequest、SimulationRun 和 Document/Formula 的其它所有权不变；每次 Run 仍建立独立状态，结构缓存仅在 5.2 的明确键不变时共享，不使用无失效规则的全局可变缓存。

### 5.2 可编辑字面量与 Plan 复用

Lock 本身不改变编译语义；只要结构缓存键不变，字面量编辑在 Lock 前后都可复用 Plan。实现不是让旧 Plan 作用于新模型，而是把纯数字字面量从不可变执行结构中分离为每次 Run 的输入：

- 本方案只覆盖不带维度的普通标量 Variable，其整个公式是一个可选正负号包裹的数字节点；Data、Stock、数组、宏内部变量和特殊模型设置均不进入该通道。统一模型查询为 `Document::isScalarLiteralVariable()`；它不同于通用 Literal 分类，也不包含 Slider 等视图概念。原始变量在展开时保留所在 Document 副本的 EntityId，Plan 内直接复用现有 EntityId→StateSlot 绑定，不需要另建宏来源映射。XML 副本会重新分配 ID，因此 Controller 建立值表时按编译结构不变的 nameKey 读取源 Document 当前值，再写入 Plan 自己的 ID；不得把源 ID 与副本 ID 混用。可编辑字面量不得在优化期折叠成无法更新的固定 AST 值，也不得为了复用 Plan 而新增编译期求值。非字面量公式、结构、名称、端点和数组布局继续固定在 Plan 中。
- `SimulationRunRequest` 持有 `shared_ptr<const SimulationPlan>` 和本次 Run 的不可变字面量值表；每次 Run 使用新值表和新状态，不能原地修改共享 Plan。Worker 仍不读取 Document。
- Runner 在任何初始化或求值任务之前，将本次字面量值直接填入 ValueArena Slot；Plan 不为这些字面量生成 CompiledFormula、DAG 节点或初始化/求值任务。输出顺序、Slot、名称/单位和结果元数据仍保留，原始公式文本继续由 Document 保存。这样不存在旧 AST 覆盖新值的问题，也不需要用拓扑任务包装常量写入。字面量当前值和模型修订一并进入 Run 元数据，`scalarLiteralValue(nameKey)` 只读查询历史值，历史 Run 不随当前编辑改变。未显式传值的同步 Runner 从 Plan 保留的源 Literal AST 建立本次值表，只读取数字及正负号，不求值一般表达式；Controller/Worker 总是显式传值。

`INITIAL(X)` 与直接字面量不是同一机制：`INITIAL` 可以在初始时刻对任意表达式求值，并按调用点/数组元素缓存供运行期读取，仍有 CachedValue 状态、初始化依赖和执行任务；直接字面量只是 Run 前已知输入，不需要执行公式或缓存调用点。即使 `INITIAL(1)` 的数值也恒为 1，也不能据此把一般 `INITIAL(X)` 当成字面量删除。
- DocumentController 分别维护结果修订和编译修订。纯字面量数值变化只使旧结果过期，不增加编译修订；其它现有仿真语义变化继续增加两者。Document reset、设置变化、结构/名称/端点变化和外部数据输入变化使缓存失效。
- 多次 Run 共享 Plan 只减少编译，不共享积分状态、随机流、取消标记、运行历史或 Worker 代次。

### 5.3 验收边界

同一结构至少验证：修改标量字面量后第二次 Run 不调用完整编译且使用新值；Stock 初值、Euler/RK4 和取消/重置保持正确；非字面量编辑仍重新编译；旧 Run 的值和元数据不变。性能对照同时记录完整编译调用次数和 Run 耗时，不能只以 Lock 状态推断命中缓存。

## 6. 编译与执行顺序

### 6.1 编译阶段

1. 运行设置、语法、名称、端点和函数参数检查，保留 EntityId 与 SourceSpan 诊断。Stock 缺少初始公式使用 `missing-stock-initial-formula`，与普通 Variable 缺少仿真公式区分；异步入口在副本边界把诊断 ID 映射回源 Document。
2. 静态展开全部宏调用，生成独立 ExpandedModel；递归、重复输出和非法输出目标在此阶段诊断。
3. 为展开变量统一分配 StateSlot 和数组 ArrayLayout，原始 EntityId 只保留在身份边界。
4. 建立初始化依赖：Stock 初值、Constant 及被它们引用的 Auxiliary；只为初始化需求建立这套关系。
5. 建立运行期代数依赖：Auxiliary、Flow 以及输出所需的引用关系。展开输出目标已经成为对生产者的普通变量引用，生产者只求值一次，不再需要运行时输出引用栈。
6. 分别进行拓扑排序；真正的当前期代数环报错。只有 Stock、IntegratedState 或协议明确的 Delay/CachedValue 历史依赖可以形成反馈，不能按“有状态”统一跳过依赖。
7. 生成 Stock 到流入/流出 Flow 的绑定和稳定输出顺序，并绑定 Delay/CachedValue/IntegratedState 状态计划。

Compiler 只读遍历 Document 原始 AST，展开和绑定结果全部进入 Plan，不写回 Document。执行图只使用展开依赖；`analyzeDocument()` 另提供原始宏调用的源级 Causes，不参与拓扑排序，也不能替代初始化/运行期两种语义不同的执行图。

初始化图与运行期图分别构建和排序，运行期不按条件或数值重排。IF 的 THEN/ELSE 依赖集合相同则按普通 DAG 处理；集合不同则返回 `unsupported-conditional-dependencies`，即使分支各自无环或条件为数字常量也不尝试运行期调度。统一规格区分当前输出、Rate 采样和 Commit，Delay 在固定任务图中拆分状态输出与输入采样，ACTIVE INITIAL + SMOOTH 等合法反馈不需要重算 ACTIVE INITIAL。完整协议见 [状态函数依赖审计与静态执行图设计](stateful-dependencies.md)。

### 6.2 与 Vensim 求值顺序对齐

计算顺序由因果关系决定，与变量定义先后无关；初始化环和运行期代数环分别诊断。

本设计对应为：

1. **Preparation**：先求值全部 Constant。Data 读取、Data 方程和初始时间数据值属于后续 Data 阶段；首批含 Data 输入时明确拒绝运行。
2. **Initialization**：按初始公式依赖递归求值 Stock；尚未计算的输入按需递归计算，直到数值常量、外部输入或检测到环。初始环报告 simultaneous initial equation 类诊断，不能当作普通运行期环。该过程可产生初始化专用 Variable 值。
3. **Computation of Auxiliaries**：在 Stock 已有初值后，按运行期依赖计算全部 Auxiliary 和 Flow；未计算输入按需递归，终止于 Constant、Data 或当前 Stock。实际拓扑顺序在运行前确定，不依赖 Document 创建顺序。
4. **Storage of Results**：普通 Euler/RK4 在新速率计算完成后保存当前 Stock 及由这些 Stock 产生的 Auxiliary/Flow，即“Level 和由 Level 得到的值”。Difference 虽然使用相同的状态推进，但在新速率计算前记录，即“Level 和产生这些 Level 的值”；首次记录时部分 Auxiliary 可为缺失值。Diff/Difference 不在当前首批范围内，后续实现不得复用 Euler 的记录时点。
5. **Computation of Net Rates**：基于当前 Auxiliary/Flow 计算每个 Stock 的净流入。
6. **Integration**：Euler 推进一次；RK4 重复 Auxiliary/Flow 和净流量求值，但不保存阶段结果。推进后 Time 与全部 Stock 同时进入下一时刻。
7. **Continuation**：在下一时刻重复 Auxiliary 计算、按需存储、净流量和积分，直到 stopTime。

Vensim 的 ACTIVE INITIAL 会使初始化阶段与正常运行阶段的 Auxiliary 值不同。当前普通 ACTIVE INITIAL 已支持初始化/运行期公式分离，见 [ACTIVE INITIAL 设计](active-initial.md)；active eq 的 Delay 反馈漏判纳入上述统一状态依赖迁移。Reality Check 测试输入覆盖仍不属于当前范围。

Vensim `INITIAL(A)` 与 XMILE `INIT(A)` 使用相同的初始化常量语义：A 在初始时刻计算一次，运行期及 RK4 中间阶段只读取结果。编译器生成 CachedValueNode，节点持有参数 AST 和状态槽下标；CompiledFormula 登记 Initial 调用，运行前按初始化依赖顺序执行正常经过的节点，再在首轮变量初始化结束后补算被条件短路的节点。补算仍使用初始时刻及首轮初始化值，全部完成后才进入运行期。运行期遇到未初始化槽属于执行错误，不得捕获后续时刻的值。REINITIAL 共用该协议；当前没有 resumed run，因此与 INITIAL 没有行为差异。

每个调用点和数组元素拥有独立的 Run 内结果槽；普通变量不增加初始值/当前值双份缓存。CachedValueNode 不写回自身或 Document/Plan AST，Plan 保持不可变且可安全移动，结果槽随 Run 状态释放。INITIAL/REINITIAL 不参与 Delay 微分速率或历史推进，也不需要 Delay N 的历史缓冲。宏在静态展开后使用同一 CachedValue 协议，每个静态调用实例和数组元素独立分配。ACTIVE INITIAL 与 INITIAL 的缓存语义不同，不复用 CachedValueNode 或初始化结果槽；普通 ACTIVE INITIAL 使用现有 BuiltinCallNode 分阶段求值。

SAMPLE IF TRUE 每次求值先读条件：条件为真才读取并保存 input，条件为假且尚未采样时才读取 initial，其余情况只返回缓存。它必须作为整个右端公式，数组元素分别保存状态；RK 中间阶段允许更新，但 Run 只保存完整 DT 的报告值。

PREVIOUS 首参数必须是绑定的模型变量，第二参数提供首个 DT 的初始值。CompiledFormula 登记 Previous 调用；每个完整 DT 的积分阶段全部结束后，Runner 重新选择本 DT 已完成的变量值表和 DelayState，再读取首参数并写入缓存，下一 DT 才可见。不得沿用 RK 最后一个阶段的 target/time，也不得在中间阶段推进。数组按当前元素槽提交，条件短路的调用同样参与整步推进。宏展开变量同样是绑定的模型变量；XMILE 的 SELF 自反馈仍待独立依赖断环设计。

### 6.3 每个求值点

1. EvaluationContext 设置当前 time、实际 dt、startTime、stopTime。
2. 按 evaluationOrder 计算 Auxiliary 和 Flow，写入当前变量值表。
3. 对每个 Stock 读取绑定的 Flow，计算净流入导数。
4. VariableReader 只接受当前值表中已经计算的值；顺序错误或缺失值直接报错，不以 0 代替。

RK4 的每个阶段都重新计算全部相关 Auxiliary 和 Flow，不能复用上一阶段的中间值。

## 7. 积分算法

设当前时间为 `t`、步长为 `h`、Stock 向量为 `S`，净流入函数为 `f(t, S)`。本节区分积分语义与本项目首批附加约束。

Euler：

```text
S(t+h) = S(t) + h * f(t, S)
```

Euler 假定当前时刻求得的速率在整个步长内保持不变。单步误差与 h² 同阶，完整仿真的全局误差与 h 同阶；这与文档中的“Euler 不够精确”原因一致。

RK4：

```text
k1 = f(t,     S)
k2 = f(t+h/2, S + h*k1/2)
k3 = f(t+h/2, S + h*k2/2)
k4 = f(t+h,   S + h*k3)
S(t+h) = S + h*(k1 + 2*k2 + 2*k3 + k4)/6
```

- k1～k4 是完整 Stock 向量对应的阶段导数，不是逐个 Stock 独立推进。
- 阶段值写入独立工作区，只有整步成功后才提交为新的当前状态。
- 时间由起点、步序号和 dt 派生，并对终点使用短步长，避免累积浮点加法无限接近 stopTime。
- 初始点、每个保存间隔和最终停止点写入结果；RK4 阶段值不作为时间序列样本。
- 任何阶段产生 NaN/Inf、读取失败或取消时，不提交该阶段；Run 保留已完成前缀并报告失败/取消，不把它标记为成功。

### 7.1 精度与固定步长

Vensim 资料给出的误差阶数为：RK2 单步 O(h³)、全局 O(h²)；RK4 单步 O(h⁵)、全局 O(h⁴)。本项目首批只实现固定步长 Euler 和 RK4；RK2 可作为后续独立方法，不因公式简单就自动加入。

固定 DT 下，Euler 每个区间计算一次净流量，RK2 两次，RK4 四次。可以把求值次数作为 profile 的正确性计数，但不得宣称实际墙钟时间严格呈 1:2:4，因为结果存储和其他工作也占用时间。

TIME STEP 的选择至少考虑：

- 小于模型显著变化的最短周期；固定步长方法通常还应小于最短时间常数的 1/3。
- 不大于 SAVEPER，并能按合适频率读取测试输入和外部数据。
- 若出现逐步正负交替、周期约为 2×DT 的可疑振荡，应减小 DT 检查数值稳定性，而不是把它直接解释为模型行为。原文使用“frequency near twice TIME STEP”的说法存在量纲问题，测试应针对逐步振荡现象，不复述该量纲错误。
- 上述经验规则不是正确性证明；最终以解析解、阶数、参考模型和黄金文件验证为准。

### 7.2 自动调整步长（后续）

Vensim 的自动 RK 步长不是首批功能。后续专项设计必须对齐以下资料语义：

1. 先执行一个完整 RK2/RK4 步，再用两个半步重复；比较两种结果。
2. 任一 Level 的差值同时超过 ABSOLUTE TOLERANCE 和由 RELATIVE TOLERANCE 隐含的相对误差界限时，判定失败并将内部步长减半；整个 TIME STEP 未检测到误差时可加倍，但不超过 TIME STEP。
3. 两个容差可由模型常量方程提供，只使用初始值，缺省均为 0.001；不能每个阶段重新读取变化的容差。
4. 内部步长不作为 TIME STEP 或结果公开；Vensim 将其限制为不小于 TIME STEP/256，无法达到精度时在每个失败区间警告。
5. 可变 TIME STEP、内部步长状态和“至少与固定半步一样准确”的资料声明都需要独立验证，不能未经验证并入固定步长 Runner。

## 8. 结果与运行控制

首批每个可见语义变量可以输出一条标量序列；内部派生缓存不进入公开结果。结果中的 EntityId 用于回查当前 Document，名称显示在读取时完成，不把 displayName 当作结果身份。

Runner 提供同步 `run()` 和协作式 `cancel()` 语义。首批 UI 可以先保持模态进度并处理取消；引入后台线程时，取消标志必须线程安全，且不得在运行中修改 Document。

Runner 的 ExecutionStatus 区分 NotStarted、Running、Completed、Cancelled 和 Failed。SimulationRun 只表示已经进入 Completed、Cancelled 或 Failed 的终态结果，不表示 NotStarted/Running。

错误报告包含运行状态、已保存样本数、失败时间、EntityId、公式 SourceSpan 和可读原因。取消不是数值错误，失败也不删除已有历史 Run。

## 9. 状态函数与随机性的后续边界

这些功能不能通过在当前 Evaluator 中增加静态变量实现：

- INTEG、DELAY、SMOOTH、INIT、PREVIOUS 等每个动态调用实例需要独立状态槽；状态身份必须包含公式调用位置、数组元素和宏调用路径。
- 宏递归会动态产生调用实例，不能在未定义状态分配规则前支持带状态宏。
- 随机数生成器归单次 Run 所有，固定种子必须可复现；Vensim 每次实际调用都取新值，因此 Euler/RK4 每个阶段、宏实际调用和数组元素均独立取样。详见 [随机函数设计](random-functions.md)。
- STEP/PULSE 的跳变点归属和 DELAY 初始化必须先形成书面规范及边界测试。Lookup 的域内/域外规范与测试见 [Lookup 模型与求解器设计](lookup.md)。
- Vensim RK 积分在一个区间内冻结外生输入和 STEP/PULSE/RAMP 测试输入；纯延迟 FIXED/MATERIAL/INFORMATION 在该 RK 计算内不变化，MESSAGE 总返回零。TIME 本身仍按 RK 阶段推进，不能把“冻结测试输入”误实现为冻结时间。STEP/PULSE/PULSE TRAIN/RAMP 已实现该边界；外生 Data、延迟和 MESSAGE 仍不支持。
- 自动步长 RK 的输入冻结和状态提交边界也必须在对应专项中验证，不能沿用每个内部子步重新读取测试输入的实现。
- 上述功能分别设计、实现、测试和 profile，不作为首批标量引擎的隐含承诺。

## 10. 正确性验证

每个引擎阶段同时提供 Qt Test 和可重复 Release profile，先 Release 后 Debug 全量回归。

首批自动化验证至少包括：

1. **解析解**：指数增长/衰减、Logistic、二阶欠阻尼振荡；容差随方法和 DT 标定，不对所有场景共用一个任意容差。
2. **积分阶数**：步长逐次减半，Euler 全局误差呈 O(DT)，RK4 呈 O(DT⁴)；同时验证阶段公式读取正确时间。
3. **存量恒等式**：终值等于初值加全部净流入积分；封闭子系统总量守恒，同一 Stock 的流入与流出不会重复计算。
4. **执行顺序**：多层 Auxiliary、双向反馈经 Stock、初始化依赖、代数环和缺失值。
5. **时间边界**：零时长、最后一个短步、保存间隔、取消、NaN/Inf、溢出保护。
6. **真实模型**：使用 SDXorg ABS、eval_order、Teacup、chained_initialization 和 SIR 的对齐设置及参考结果；与 Vensim 比较时必须使用相同积分方法和 DT。SIR 的守恒量是初始 Stock 总和 1005，而 total_population=1000 仅用于感染率归一化。参考 CSV 按文本有效数字设置舍入容差，解析解测试另按积分方法和 DT 标定数值误差。
7. **黄金文件**：保存确定性基准输入、样本时间、结果与容差；文件包含生成语义版本，不能用当前错误结果重写黄金文件来消除失败。

## 11. 性能 profile

新增独立 SimulationProfile，不混入公式或编辑器计时。固定模型规模、步数、保存点数和积分方法，至少输出：

- compile；
- Euler / RK4 每步和每求值点耗时；
- 结果写入与按 EntityId 查询耗时；
- 实际步数、保存点数、状态数和结果校验和；
- 可选峰值内存及结果内存估算。

优化前必须保留正确性校验和与同场景基线。不得通过减少保存点、跳过公式或把失败运行计入吞吐量改善数据。标量 Literal 的完整编译次数、复用耗时和 Lock/Slider 更新场景见 [Literal 与 Plan 复用 Profile](../profile/literal-plan-reuse.md)。

## 12. 分阶段实施

1. **设置与模型边界**：SimulationSettings、Document 校验、QDS/XMILE 设置往返及不支持积分方法诊断。
2. **标量编译与 Euler**：初始化/运行期拓扑排序、Stock 净流入、同步 Runner、不可变 Run、解析解和不变量。
3. **RK4**：完整阶段状态、实际 DT、阶数与阶段时间验证。
4. **运行控制与结果接口**：取消、失败前缀、进度及 UI 只读访问；多 Run 管理单独审查。
5. **结果可视化**：折线图、数据表和导出；图表库经原型 profile 后决定。界面结构、不可变运行副本和 Worker 生命周期见 [模拟器界面设计](simulation-ui.md)。
6. **扩展语义**：数组执行、纯时间输入、Lookup、历史/状态函数、随机函数和外部 Data，各自独立设计门禁。Lookup 核心模型与求解边界见 [Lookup 模型与求解器设计](lookup.md)。
7. **实验能力**：参数扫描、多 Run 对比和蒙特卡洛，在单 Run 正确性与复现性验证完成后实施。

每个阶段独立实现、测试、profile、Release 后 Debug 全量回归和审核；不在一个阶段中顺带实现后续函数或 UI。

## 13. 当前待审查决策

- Stock 与显式 INTEG 共用积分内核；FORCST/TREND 的内部 AV 使用同一数值方法，状态语义分别由各自 Plan 管理。
- SimulationSettings 归 Document，运行 Plan/State/Run 归独立仿真层。
- 首批采用同步运行，不在未解决 Document 生命周期前引入后台线程。
- saveInterval 首批限定为 DT 整数倍，最后允许短步。
- 非有限数值立即失败并保留已完成前缀，不静默截断或替换为 0。

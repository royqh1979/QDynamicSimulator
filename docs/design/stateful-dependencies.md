# 状态函数依赖审计与静态执行图设计

状态：静态依赖规格、独立 DependencyAnalyzer、CachedValue 分阶段依赖及 Delay 输出/采样任务拆分均已实现，Release/Debug 全量均为 19/19。当前行为以 `Simulation.cpp`、`DependencyAnalysis.cpp` 与 `Evaluation.cpp` 为准。

## 1. 审计结论

SMOOTH 没有被漏出 Delay 类。它与其它 Delay 函数一样使用 `DelayNode/DelayPlan`；问题在于编译器把“当前输出求值”“每阶段状态输入采样”和“整步提交”压缩成同一种运行期引用，导致变量级依赖图无法表达合法历史反馈。

首轮审计确认了以下问题；CachedValue 项在阶段 2 修复，Delay 项在阶段 3 修复：

1. `ACTIVE INITIAL + SMOOTH` 参考模型被 `unsupported-runtime-scheduling` 误拒。初始化图本可得到 `A=1、S=1`；运行期也存在固定顺序，不需要 DT 内重算 A。
2. 仅删除上述专门拒绝仍不够：运行期拓扑只对 Stock 和 INTEG owner 断边，Delay 输入仍形成 `A↔S` 的当前期假环。
3. 不能简单把所有 Delay owner 加入现有 `integratedStates`。DelayNode 同时返回状态和采样输入，跳过依赖后可能让输入尚未求值就被采样；RK4 中间阶段还可能读取上一阶段发布的变量值。
4. 审计时，PREVIOUS 的 input 被同时加入初始化和运行期依赖，与“初始化只读 initial、整步结束才采样 input”的协议不符；阶段 2 已改为 Commit，并从 Scheduling 排除。
5. 审计时，INITIAL/REINITIAL 的运行期仍保留 input 依赖；阶段 2 已改为仅 Initialization，SAMPLE IF TRUE 的 initial 也采用相同边界。
6. Delay 的可选 initial、N 阶 order 等参数默认也进入运行期依赖，与实际只在初始化读取的协议不符；阶段 3 已按函数协议修正，显式 initial 的初始化不再读取 input。
7. 审计时的 `hasDelayFeedback()` 是 ACTIVE INITIAL 专用语法检查，既误拒可静态处理的反馈，也不能替代通用传递依赖和当前代数环检查；阶段 3 已删除该旁路。

参考模型：

```text
A = ACTIVE INITIAL(S + Time * SIN(Time), 1)
S = SMOOTH(A, 0.5)
```

按“发布 S(t) → 计算一次 A(t) → 采样 A(t) → 计算并推进 SMOOTH”的固定协议计算完整 `0…10` 序列，与 `tests/data/active-initial-circular-pysd.csv` 的 A、S 全精度结果逐项误差均为 0。因此此前“该例必须同一 DT 重算 active 或动态调度”的结论作废。

## 2. 分类原则

`FunctionStateKind` 继续描述状态存储和推进协议，不能独自决定依赖边。依赖编译需要两个正交维度：

- **调用输出如何产生**：当前代数计算，或读取 Run 内既有状态；
- **每个参数在何时读取**：随调用输出、仅初始化、每阶段速率/采样，或完整 DT 提交。

不能按“有状态就断环”，也不能按函数名散写特判。FORECAST/TREND 虽有内部状态，当前输出仍依赖当前 input；INITIAL/PREVIOUS 虽同属 CachedValue，输入读取时间却不同。

### 2.1 调用输出分两类

| 输出类别 | 含义 | 代表 |
| --- | --- | --- |
| `Algebraic` | 当前输出由本次调用的当前输入和既有状态共同计算；当前输入边必须保留 | 普通函数、随机函数、ACTIVE INITIAL、SAMPLE IF TRUE、FORCST/FORECAST、TREND |
| `StoredState` | 当前输出读取当前阶段已经存在的状态；状态输入不自动成为当前输出的代数依赖 | Stock、INTEG、Delay 主返回及管线输出、INITIAL/REINITIAL、PREVIOUS |

`StoredState` 不排除显式的当前参数依赖。例如连续物料 Delay 的主返回为 `level/delayTime`，仍依赖当前 delayTime；该依赖由参数规格单独声明。

SAMPLE IF TRUE 在条件成立时返回当前 input，所以是 `Algebraic`，不能按缓存值断环。ACTIVE INITIAL 只是按阶段选择公式，本身不是 `StoredState`。

### 2.2 参数读取分四个具体阶段

| 阶段 | 含义 |
| --- | --- |
| Initialization | 仿真初始化，建立初始变量值和状态 |
| Evaluation | 某个 Euler/RK 阶段为当前输出求值 |
| Rate | 某个 Euler/RK 阶段采样状态输入或计算导数，不表示当前输出代数依赖 |
| Commit | 完整 DT 积分结束后提交，例如 PREVIOUS 读取 input |

静态规格使用相对策略，避免嵌套调用把外层阶段重置：

| 参数策略 | 含义 |
| --- | --- |
| `Caller` | 与调用本身在同一阶段求值；普通函数默认使用 |
| `Initialization` | 只在 Initialization 读取 |
| `Rate` | 延迟到对应阶段的 Rate/采样任务读取 |
| `Commit` | 只在完整 DT 的 Commit 读取 |
| `RuntimeCaller` | 初始化阶段不读取；在调用所处的任一运行阶段随调用读取 |

两个正交修饰覆盖复合情况：

- `alsoRate`：除主策略外，还在 Rate 阶段使用；例如 FORECAST input 同时参与当前输出和内部状态速率。
- `initializationFallback`：没有显式 initial 参数时，额外在 Initialization 读取；用于 Delay input。存在显式 initial 时不增加输入初始化边。

因此不需要为每种组合增加一个枚举值，也不需要在编译器中用 `nameKey ==` 判断函数。

## 3. 全状态函数审计表

下表描述目标语义。`Caller` 在顶层变量公式中分别体现为 Initialization 或 Evaluation；嵌套在 Rate/Commit 表达式中时保持外层阶段，不被普通函数签名重置。

| 函数 | 输出 | 参数依赖规格 | 当前审计结果 |
| --- | --- | --- | --- |
| 普通纯函数、TIME/DT、随机函数 | Algebraic | 全部 `Caller` | 默认规则即可；随机流不是历史断环依据 |
| ACTIVE INITIAL | Algebraic | active=`RuntimeCaller`；initial=`Initialization` | 参数阶段正确；Delay 反馈专门拒绝错误 |
| INTEG/INTEGR | StoredState | rate=`Rate`；initial=`Initialization` | 现有阶段划分和状态输出断环可保留 |
| FORCST/FORECAST | Algebraic | input、averageTime=`Caller+alsoRate`；horizon=`RuntimeCaller` | 当前输出依赖 input，不能按 INTEG 断环；初始化不读取 horizon |
| TREND | Algebraic | input、averageTime=`Caller+alsoRate`；initialTrend=`Initialization` | 同上；initialTrend 阶段划分正确 |
| NPV/NPVE | Algebraic | stream=`Caller`；discount rate=`Caller+alsoRate`；init val=`Initialization`；factor=`Caller` | 当前输出包含 stream 的当期贡献，初始化必须先求值 stream；accum 和 df 只在完整 DT 递推，不启用 Delay 独立采样任务 |
| INITIAL/REINITIAL | StoredState | input=`Initialization` | 阶段 2 已移除运行期 input 边 |
| PREVIOUS | StoredState | input=`Commit`；initial=`Initialization` | 阶段 2 已修正初始化/运行期边；Commit 保留在 Causes，不进入 Scheduling |
| SAMPLE IF TRUE | Algebraic | condition、input=`Caller`；initial=`Initialization` | 阶段 2 已移除 initial 运行期边；condition/input 当前依赖保留 |
| DELAY1/DELAY3、DELAYP | StoredState | input=`Rate+initializationFallback`；delayTime=`Caller+alsoRate`；可选 initial=`Initialization` | 阶段 3 已拆分输出与输入采样，delayTime 同阶段缓存复用 |
| SMOOTH/SMOOTH3 及 SMTH 别名、I 变体 | StoredState | input=`Rate+initializationFallback`；delayTime=`Initialization+alsoRate`；可选 initial=`Initialization` | 阶段 3 已拆分；Information 输出不依赖当前 delayTime |
| DELAY N | StoredState | input=`Rate`；delayTime=`Caller+alsoRate`；initial、order=`Initialization` | 阶段 3 已拆分；N 有显式 initial，不需要 input 初始化回退；离散输出协议保持不变 |
| SMOOTH N | StoredState | input=`Rate`；delayTime=`Initialization+alsoRate`；initial、order=`Initialization` | 阶段 3 已拆分，离散输出协议保持不变 |
| XMILE DELAY、DELAY FIXED | StoredState | input=`Rate+initializationFallback`；delayTime、可选 initial=`Initialization` | 阶段 3 已拆分；Fixed 的 delayTime 只在初始化确定管道 |
| SHIFT IF TRUE | StoredState | var/cond/size/accum/inval=`Commit` | 完整 DT 积分后移动一次并缓存移出量；RK 中间阶段只读，目标通过 COW 修改 |
| DELAY CONVEYOR | StoredState | input/ctime/leak=`Rate`；initprofile/inittot/initctime=`Initialization` | 连续 Level 和 output/sample 分离，leak 作用于全部 Level |
| DELAY BATCH | StoredState | input=`Commit`；bsize/btime=`Caller`；inibatch/initime/inibacklog=`Initialization` | 实际步开始处理事件并冻结输出，完整 DT 只累积 input，RK 中间阶段不推进 |
| QUEUE FIFO | StoredState | inflow/outflow=`Commit`；profile/initial/ageRange=`Initialization` | 离散分箱和整步提交，不启用 Delay 拆分调度 |
| QUEUE AGE AVERAGE/OLDEST/IN RANGE | StoredState | queue/quant/min/max=`Caller` | 读取同一 Run 的队列分箱，不新建缓存 |

补充边界：

- DELAYP 的主返回和 pipeline 输出都属于同一 `StoredState` 调用；输出参数不建立一套平行依赖规则。
- 离散 N/Fixed 的输出在 DT 内冻结，只影响发布和推进时点，不改变“状态输出与状态输入分开”的分类。
- DataSeries 尚未实现；后续实现前必须补齐同级审计，不得直接复用 Delay 或 CachedValue 的依赖边。ArrayShift 和 QueueState 的 FIFO、年龄查询、Conveyor、DELAY BATCH 已分别按上表实现。
- IF 的 THEN/ELSE 依赖集合规则不在本轮放宽；分支依赖不同仍按当前诊断拒绝，不做条件折叠或运行期选图。

## 4. 统一静态元数据

依赖规格是函数语义的一部分，适合与函数签名放在同一静态注册体系。建议逻辑结构如下，具体 C++ 声明以实现评审为准：

```text
FunctionSignature
├─ 既有 arity / FunctionId / FunctionStateKind / supported / outputs / inlineSafe
└─ dependency: FunctionDependencySpec（值）
   ├─ output: Algebraic | StoredState
   ├─ requiresSplitScheduling: bool
   └─ arguments[]: ArgumentDependency
      ├─ phase: Caller | Initialization | Rate | Commit | RuntimeCaller
      ├─ alsoRate: bool
      └─ initializationFallback: bool
```

约束：

1. 每个内置函数都有依赖规格；普通函数复用全 `Caller` 的默认规格，状态函数只登记自己的差异。
2. `FunctionSignature` 直接持有规格值，参数规则指向静态数组；编译时不再按 FunctionId 或 nameKey 二次查依赖表，不使用动态转换判断函数类别。
3. 别名共享同一 FunctionId 的规格；参数个数先按既有 Signature 校验，`initializationFallback` 根据实际是否存在 initial 参数生效。
4. 规格只描述依赖，不塞入 Delay 阶数、状态槽、NodeType、执行函数指针或运行期缓存。
5. 增加静态注册测试：每个支持仿真的函数规格非空、参数覆盖完整、修饰组合合法、别名一致。

## 5. 统一编译流水线与分析分层

### 5.1 先定义职责，再决定封装形式

编译应与 MacroExpander、Optimizer 一样形成职责明确、可独立测试的流水线。阶段名称来自实际职责，不先定类名再机械拆分；一个阶段可以由类、函数或命名空间实现，不创建只有转发没有独立职责的空壳。

```text
Document / 原始公式与校验
            ↓
MacroExpander：静态宏展开
            ↓
Optimizer：可选 AST/DAG 优化
            ↓
绑定：Bound AST、StateSlot、状态计划、直接绑定事实
            ↓
DependencyAnalyzer：Initialization / Evaluation / Rate / Commit 依赖
            ↓
需要拆分状态采样？
   否 ↓               ↓ 是
直接形成变量任务    高级图细化：增加 SampleStateInput、重写对应边
   ↓               ↓
ExecutionScheduler：统一拓扑排序、环诊断、固定任务顺序
            ↓
SimulationPlan 总装
```

各阶段的数据契约和边界：

| 阶段 | 主要输出 | 明确不负责 |
| --- | --- | --- |
| MacroExpander | ExpandedModel、展开诊断 | 名称到 StateSlot 的运行绑定、执行图 |
| Optimizer | 优化后的 ExpandedModel/AST | 状态依赖解释、拓扑调度 |
| 绑定 | Bound AST、StateSlot/数组布局、状态调用计划、直接引用和输出生产者等绑定事实、功能标志 | 阶段依赖图、断环、拓扑顺序 |
| DependencyAnalyzer | 初始化、当前求值、Rate、Commit 依赖及 Causes 引用 | 再次名称解析、最终拓扑排序 |
| 高级图细化 | 拆分后的状态输出/输入采样任务和对应边 | 提前发出当前代数环诊断 |
| ExecutionScheduler | 初始化/运行期固定任务顺序和环诊断 | 函数语义解释、名称绑定 |
| Plan 总装 | 不可变 SimulationPlan | 隐藏执行上述任一算法阶段 |

绑定需要符号表、StateSlot 和直接引用信息，也可以自然地产出这些绑定事实；后续 DependencyAnalyzer 必须复用它们，不再按 nameKey 查找模型对象。绑定不需要知道派生执行顺序。独立封装的目的不是禁止绑定器产生依赖事实，而是把“直接绑定事实的生产”“阶段依赖的解释”和“调度”分开。

名称解析的位置因此明确为：MacroExpander 解析宏、形参和展开实例名称；绑定阶段把展开后的变量 ReferenceNode 解析为 EntityId/StateSlot，并确定函数、状态调用和输出生产者。DependencyAnalyzer 只消费这些绑定事实和函数依赖规格。例如 `A=SMOOTH(B,1)` 在绑定后已经知道 B 的 StateSlot 和 SMOOTH 的 Delay 状态下标，依赖分析只需把该引用归入 Rate，不再执行 `findByName("b")`。源级 `analyzeDocument()` 为编辑器校验和 Causes 做的名称分析属于另一通道。

`compileSimulation()` 只负责按上述契约编排、传递诊断和移动结果，不再让同一个编译对象同时隐含绑定、阶段依赖分析、图细化和拓扑调度。旧路径迁移完成后不得保留另一套依赖收集旁路。

### 5.2 基础与高级分析共享后端

1. 两个路径共享依赖规格、初始化/运行期阶段规则、IF 诊断、Causes、最终拓扑排序和错误报告，不复制两套完整分析器。
2. 高级细化必须发生在最终环诊断之前。基础分析不得先对可拆分状态反馈发出 `simultaneous-equations`，再由高级阶段撤销错误。
3. 功能标志在宏展开后的 AST 绑定阶段收集，不额外扫描原始 Document，避免漏掉宏内 Delay。优化仍先于绑定执行。
4. 是否启用高级细化由静态规格中的 `requiresSplitScheduling` 决定，不使用“存在任意 Stateful Node”的笼统条件。当前 Delay/SMOOTH 系列需要；PREVIOUS、INITIAL/REINITIAL、Stock/INTEG、ACTIVE INITIAL、FORCST/TREND、SAMPLE IF TRUE 和随机函数不需要。
5. 后续节点只有在确实需要拆分状态输出与输入采样时才设置该标志；仅“能断环”或“内部有状态”不足以触发。
6. 只要模型包含拆分节点，无论是否实际形成环都走同一高级细化与执行协议。不得非循环时合并求值、成环时才拆分，避免随机参数顺序、RK4 阶段状态和副作用出现两套语义。
7. 简单路径只减少编译期图细化和运行期采样任务，不改变函数依赖规格或数值语义；两条路径的纯代数环诊断必须一致。
8. 每个阶段都有独立输入/输出测试；流水线另做端到端测试，避免只能靠完整 compileSimulation 定位阶段错误。

## 6. 目标执行图

### 6.1 变量求值与状态输入采样不是同一个任务

现有变量级图把 DelayNode 的“返回状态”和“读取 input”当作一次不可分求值，无法同时满足以下不变量：

- 读取状态输出的变量必须看到当前 Euler/RK 阶段的状态；
- 状态输入必须在该阶段已经算好后采样；
- 状态输入不得反向构成当前输出的代数环。

目标 Plan 在同一编译期固定任务图中区分：

```text
EvaluateVariable
├─ 计算普通代数输入
├─ StoredState 调用只读取当前阶段状态
└─ 发布变量当前值

SampleStateInput（每个需要独立采样的调用点）
├─ 读取 Rate 参数
├─ 保存 input/delayTime 等本阶段速率输入
└─ 不重新定义主变量的当前代数输出
```

现有执行职责按以下方式映射，不新建一套平行状态机：

- Delay：拆分同一 DelayNode 的输出读取和输入采样；每个调用点生成采样任务。连续/离散、Material/Information/Fixed 仍复用现有 DelayPlan/DelayState。
- Stock/INTEG：继续使用现有状态发布、净速率/integratedRates 和积分提交路径。
- FORCST/TREND：当前代数输出与内部输入保存在同次求值中完成，不按 StoredState 处理。
- PREVIOUS：普通求值只读缓存；现有 `advancePreviousValues()` 继续承担 Commit。
- INITIAL/REINITIAL、SAMPLE IF TRUE：继续复用 CachedValueNode，按各自输出类别和参数规格建边。

不需要新增 FormulaNodeKind，也不需要为每种函数新增 NodeType。任务结构属于 SimulationPlan，调用节点仍由 Plan 自持有，任务只保存 Plan 内稳定绑定。

### 6.2 固定拓扑，不做运行期调度

初始化仍建立独立 Initialization 图。运行期图包含 EvaluateVariable 与必要的 SampleStateInput 任务：

- `Caller`/当前输出引用形成普通值依赖；
- `Rate` 引用指向对应采样任务，不指向状态输出；
- 所有采样完成后才计算 Delay rates 并进入积分提交；
- `Commit` 不加入每阶段拓扑，完整 DT 后按现有协议执行；
- 图在编译期排序，Run 不创建图、不按条件重排、不重复求值 ACTIVE INITIAL。

SMOOTH 循环可形成：

```text
Evaluate S：读取当前 DelayState，发布 S(t)
Evaluate A：读取 S(t)，计算一次 A(t)
Sample S.input：读取 A(t)，保存本阶段输入
Delay rates / integration：推进到下一状态
```

RK4 每个中间阶段先从对应 `stageDelays` 发布 S，再计算 A，因此不会读到上一完整 DT 或上一 RK 阶段的 S。输入采样仍在本阶段 A 完成后进行。

Delay 输出所需 delayTime 与 Rate 共用同阶段已求值结果，不能为输出和采样分别随机取样或重复求值。嵌套或多个 Delay 调用按调用点登记任务，不能假设一个变量至多一个状态调用。

统一拓扑后，只在存在 Delay 时执行相邻合并：所属公式只有一个 Delay 且 output/sample 相邻时生成专门 combined 任务，直接复用同一 DelayNode/DelayState，不创建运行期融合 Hash、映射或辅助容器。反馈和不相邻任务保持拆分，不改变固定执行顺序。性能对照见 [Delay 输出/采样拆分性能回退分析](../profile/delay-task-split.md)。

### 6.3 执行依赖与 Causes 分离

当前 DependencyAnalysis 已分别保存 Initialization、Evaluation、Rate、Commit、Scheduling 和 Runtime/Causes；`m_references` 使用 Runtime/Causes，拓扑使用 Scheduling。完整结构包括：

- 初始化依赖；
- 当前输出求值依赖；
- Rate/采样依赖；
- Commit 引用；
- 对外 Causes 所需的语义引用并集。

从执行图中移除历史输入边，不等于从 Causes 中删除因果关系。`analyzeDocument()` 继续负责源级分析，不能替代 Plan 的分阶段执行图。

## 7. 接受与拒绝边界

编译期应明确接受：

- 由 StoredState 输出断开的直接/间接反馈，且剩余当前代数图无环；
- ACTIVE INITIAL 初始环已由 initial eq 断开、运行期由 Delay 状态断开的模型；
- PREVIOUS 的合法离散反馈；
- INITIAL/REINITIAL 初始化无环、运行期只读缓存的模型。

仍应拒绝：

- 剩余当前代数环，包括 FORCST/TREND 当前 input 形成的环和 SAMPLE IF TRUE 当前输入环；
- 真正的 Initialization 环，即使运行期存在历史状态也不能放行；
- 物料 Delay 经当前 delayTime 形成的代数环；
- 需要条件选图、隐式联立求解、运行期动态拓扑的模型。

`unsupported-runtime-scheduling` 不再作为 ACTIVE INITIAL + Delay 的笼统诊断。只有审计后确实无法形成固定任务图的协议才可保留专门错误；普通当前期环继续使用 `simultaneous-equations`，初始化环使用 `simultaneous-initial-equations`。

## 8. 正确性与性能不变量

1. 每个具体阶段、每个参数按协议至多求值一次；Delay 输出与采样不得重复读取 delayTime 或随机表达式。
2. 状态输出对应当前 Euler/RK 阶段；整步提交只在完整 DT 成功后发生。
3. 不通过变量创建顺序、ID 顺序或“有状态就跳过”得到碰巧正确的结果。
4. 非循环模型输出和 checksum 不变；合法反馈按参考序列验证，非法代数环继续有明确诊断。
5. 依赖规格全部编译期解析，运行期不查函数注册表、不建图、不动态分配任务。
6. Profile 至少记录编译/运行分阶段耗时、任务和调用次数、input/delayTime 读取次数、状态数、分配和 checksum；纯无状态模型不得因新任务机制增加逐变量动态分派。

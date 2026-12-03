# 状态函数分类与节点设计

## 1. 分类原则

按状态所有权、历史需求和推进方式分类，不按函数名称或“是否有状态”分类。一个类别只有在协议相同的情况下才共用一个 NodeType，不因函数名称增加类型。

普通数学、时间、数组和 Lookup 函数由当前输入决定，分别使用 BuiltinCallNode、LookupCallNode，不进入以下状态类型。宏调用在编译期静态展开，不再是运行时 CallTargetKind；宏内状态函数与宏外使用相同节点和状态协议。

一类独立状态协议只对应一种节点职责，不为每个函数增加类型。FormulaNodeKind 只表示 Call 等表达式结构；CallTargetKind 表示 Unresolved/Builtin/Lookup，FunctionStateKind 表示 None/Delay/CachedValue 等状态协议，三者不得混用。BoundCallNode 统一 nameKey、arguments、SourceSpan 和状态协议；具体节点只持有自己的绑定信息，不再保留 BoundCallKind 平行分类。调用节点迁移见 [调用节点体系重构方案](../history/2026-11-29-call-node-hierarchy-done.md)，正交 Kind 体系见 [公式节点与函数分派重构](../history/2026-11-29-function-dispatch-done.md)。

## 2. CachedValue：轻量缓存值

代表：

- INITIAL/INIT：初始化值保持不变；[INITIAL](https://www.vensim.com/documentation/fn_initial.html)。
- REINITIAL：与 INITIAL 相同，只有 resumed run 才重新计算；[REINITIAL](https://www.vensim.com/documentation/fn_reinitial.html)。
- SAMPLE IF TRUE：条件为真时更新采样值，否则保持；[SAMPLE IF TRUE](https://www.vensim.com/documentation/fn_sample_if_true.html)。
- PREVIOUS：返回上一 DT 的值，首个 DT 使用 initial；XMILE 第 3.5.6 节。

统一使用 CachedValueNode，`cachedValueKind()` 为 Initial/Reinitial/SampleIfTrue/Previous。每个调用点和数组元素只有 value 与 initialized，不保存历史序列、速率或延迟时间。

节点类型只表达协议，具体更新规则不同：

- Initial/Reinitial：初始化后只读，Reinitial 仅在将来的 resumed run 协议中重新计算；
- SampleIfTrue：每次求值按条件更新，RK 中间阶段允许变化，报告值按完整时间步保存；官方要求整个右端公式；
- Previous：第一参数按 XMILE 是变量，第二参数是初始值表达式；每个完整时间步推进一次前值，RK 中间阶段不得推进。整步提交前明确重新选择本 DT 已完成的变量值和 DelayState，不得读取 RK 最后一个阶段的临时工作区；提交后下一 DT 才可见新前值。

依赖阶段与执行求值一致：INITIAL/REINITIAL 的 input 仅属于 Initialization；PREVIOUS 的 input 仅属于 Commit，保留在 Causes 但不进入 Scheduling；SAMPLE IF TRUE 的 condition/input 保留当前代数依赖，initial 仅属于 Initialization。统一规格见 [状态函数依赖审计与静态执行图设计](stateful-dependencies.md)。

INITIAL/REINITIAL 的 input、PREVIOUS 的 input/initial，以及 SAMPLE IF TRUE 的 input/initial 都按纯缓存协议原样保存 NA。SAMPLE IF TRUE 的 condition 必须可解释为布尔值，NA 条件在求值 input/initial 和写入任何当前调用缓存前明确失败；数组条件在首个写入循环前完成当前调用范围的检查，不得把哨兵的非零值当成真。

InitialNode 已迁移到 CachedValueNode，不保留 DelayKind::Initial 或另一套平行状态。CachedValueState 与 DelayState 分离。CompiledFormula 登记 Initial/Previous 调用点，分别用于初始化补齐和整步推进；指针只指向同一 CompiledFormula 自持有的稳定节点。

## 3. Delay：历史与延迟推进

代表：

- DELAY、DELAY1、DELAY3、DELAY N：固定或物料延迟；
- DELAYP：三阶延迟及管线数量；
- DELAY PROFILE：按 Lookup 分布的延迟；
- SMOOTH、SMOOTH3、SMOOTH N 及别名：信息平滑；
- DELAY FIXED：固定时间离散延迟。

使用 DelayNode 和 DelayPlan/DelayState。Fixed/Material/Information 等 DelayKind 只描述真正的历史/延迟协议。DelayP 复用三阶状态并增加管线输出，不新增 NodeType；Delay Profile 需要在同一历史状态类别中扩展分布语义。

TIME SHIFT 不属于此类，见 DataSeries。

Delay 的 input、delay time、初始值和阶数参数只接受非 NA 的有限数值。NA 不参与物料/信息历史或斜率运算，遇到时在状态写入前明确失败；普通 NaN/Inf 继续沿用原错误通道。

## 4. IntegratedState：显式积分状态

代表：

- INTEG/SINTEG：显式积分及带边界/量化积分；
- FORCST/FORECAST：预测状态；
- TREND：通过内部平均状态估计趋势；[TREND](https://www.vensim.com/documentation/fn_trend.html)。
- NPV/NPVE：现金流累计与折现因子的离散递推，见 [NPV 协议](npv.md)。

DEPRECIATE BY SCHEDULE/STRAIGHTLINE 使用独立 `DepreciationNode/Plan`，不属于 IntegratedState。每个调用点和数组元素保存年龄层剩余资产、归一化 schedule、当前财期投资和下一边界；输出包含历史资产折旧与当前 stream 的首期比例，完整 DT 按实际步长归并投资并滚动财期，RK 中间阶段不提交。详见 [财期折旧设计](depreciation.md)。

INTERNAL RATE OF RETURN 使用独立 `IrrNode/Plan`，按财期保存现金流历史并求 NPV 根；无法求解或超出 [-1,1] 返回 NA。每个 TIME STEP 当前点求根一次，RK 中间阶段复用输出缓存，完整 DT 才归并历史。详见 [财期现金流设计](internal-rate-of-return.md)。

这些函数有独立的状态初值和推进规则，不是“返回缓存”或“读取历史”。INTEG/INTEGR、FORCST/FORECAST、TREND 和 NPV/NPVE 已实现，使用 IntegratedStateNode/Plan，不塞进 DelayPlan，也不复用 CachedValue。IntegratedState 与 Delay 的区别在于它不按延迟语义读取历史输入，而是定义并推进自身积分状态。NPV/NPVE 不调用通用积分器，accum 和 df 只在完整 DT 递推一次。所有参与初值、速率、平均时间、horizon、折现或现金流运算的 NA 输入均明确拒绝，不作为普通大数进入状态；INITIAL/PREVIOUS 等纯缓存协议仍可原样保存 NA。

INTEG 必须作为整个右端公式，initial 只进入初始化依赖，rate 只进入运行期依赖；其输出在运行期拓扑中与 Stock 一样作为状态断开。FORCST/TREND 各自推进内部 AV，输出仍保留当前 input 的代数依赖。Stock 与 INTEG 共用 integratedValue/weightedRate 数值内核，StockFlows 继续负责端点净速率，不维护两套 Euler/RK4 公式。

详细协议、依赖规则和参考验证见 [IntegratedState 实施记录](../history/2026-11-29-integrated-state-done.md) 与 [性能验证](../profile/integrated-state.md)。

## 5. ArrayShift：带副作用的数组状态变换

代表：SHIFT IF TRUE。

它按最右维度移动数组元素，直接修改输入变量，并返回移出量；accum 非零时返回 0。参考：[SHIFT IF TRUE](https://www.vensim.com/documentation/fn_shift_if_true.html)。

它不是 CachedValue、Delay 或普通 IntegratedState。已使用独立的 ArrayShiftNode/Plan 实现，明确：

- 输入变量的可写状态及所有权；
- 条件成立时的移动/累积规则；
- 首元素替换值和返回移出量；
- 数组维度和最右维度语义；
- Euler/RK4 阶段提交边界，避免中间阶段重复移动。

不得通过复制数组掩盖副作用，也不得将其视为只读缓存。普通阶段只读上一 DT 移出量，Stock/INTEG 积分完成后提交一次移动并同步发布输出；宏首参数按可写引用别名展开，INTEG 同步内部状态，重复写同一目标在编译期拒绝。可写目标、完整 DT 提交和 COW 边界见 [SHIFT IF TRUE 设计](shift-if-true.md)。

SHIFT IF TRUE 的 cond/size/accum/inval 以及实际选中移动的 target 区间均拒绝 NA，在当前 DT 发布前失败；未参与移动的 target 元素不受影响。NA 下标沿用非法数组选择诊断，普通 NaN/Inf 继续使用现有错误通道。

## 6. ActiveInitial：初始化专用协议

代表：ACTIVE INITIAL。

初始化时使用 initial equation，运行时使用 active equation，用于打破初始化环；[ACTIVE INITIAL](https://www.vensim.com/documentation/fn_active_initial.html)。

它不是常量缓存，不能复用 InitialNode/CachedValueNode。普通 ACTIVE INITIAL 已实现为现有 BuiltinCallNode 的分阶段求值，不需要 ActiveInitialNode/Plan：初始化只求 initial equation，运行期只求 active equation，并分别构建依赖。当前对 active eq + Delay 反馈的专门拒绝经复审属于漏判；运行期断环应由通用状态依赖协议负责，不需要 DT 内重算 ACTIVE INITIAL。全函数审计见 [状态函数依赖审计与静态执行图设计](stateful-dependencies.md)。

REINITIAL 不属于此类，仍属于 CachedValue。

## 7. DataSeries：数据序列变换

代表：

- TIME SHIFT：平移 Data 的时间轴，仅限数据方程和数值/常量 shift；[TIME SHIFT](https://www.vensim.com/documentation/fn_time_shift.html)。
- CUMULATE/CUMULATEF：数据序列累积。

这类函数产生新的数据时间序列及对应时间点，不是变量历史槽或单步缓存。已实现独立 DataVariable、DataSeries、DataCompiler 和编译期 DataPlan，不新增 DataSeries FormulaNodeKind；外部文件加载尚未实现。详见 [Data 与 NA 设计](data-and-na.md)。

## 8. QueueState：离散实体和队列

代表：

- QUEUE FIFO/ATTRIB、QUEUE AGE/ATTRIB 系列；
- DELAY BATCH、DELAY CONVEYOR 等批次/传送带函数。

它们需要队列内容、年龄、属性和批次推进，不属于 CachedValue 或普通 Delay。QUEUE FIFO 已使用独立 QueueStateNode/Plan：初始化按 Lookup 面积归一化，年龄分箱上界为 `(index+1)*DT`，最老项先出，inflow/outflow 仅在完整 DT 后采样推进，RK 中间阶段只读。AGE AVERAGE/OLDEST/IN RANGE 读取同一 Run 的队列内容，quant/min/max 每次公式求值一次，异布局通过 ArrayElementView 映射，`:NA:` 表示开放边界。

DELAY CONVEYOR 使用独立 ConveyorStateNode/Plan：初始化按 initprofile 归一化 inittot，初始输出为 `inittot/initctime`，运行期输出为末级 `Level/ctime`。Level 连续推进，`L1'=N/T*(input-L1/T-leak*L1)`，`Li'=N/T*(L(i-1)/T-Li/T-leak*Li)`，leak 同时作用于全部 Level，包括新 input。output/sample 分离，连续 Euler/RK4 阶段复用同一状态工作区。

QUEUE FIFO 的 inflow/outflow、AGE AVERAGE quant、初始量和年龄范围，以及 Conveyor/DELAY BATCH 的数值输入均拒绝 NA，不写入历史状态。唯一例外是 QUEUE AGE IN RANGE 的 min/max：NA 继续表示开放边界。普通 NaN/Inf 仍走原错误通道。

DELAY BATCH 复用 QueueStateNode/Plan 的离散实体协议，以 QueueStateKind::DelayBatch 区分，不新增 AST 节点类型。每个元素保存 backlog、在制量、完成时间和当前 DT 输出量；初始化和实际步开始处理完成/开批，bsize/btime 使用当前时刻值，完整 DT 只累积 input，RK 中间阶段只读。输出为 `outputAmount/actualDT`，支持初始在制/backlog、单批次互斥和零处理时间。详见 [DELAY BATCH 设计](delay-batch.md)。

## 9. 独立状态，不新增节点

RANDOM/NORMAL/LOGNORMAL/POISSON/EXPRND 等使用 Run 内 RandomStreamState，按 Stream ID 管理，不需要 CachedValueNode 或其它 AST 状态类型。

Macro 和 Lookup 不属于以上状态分类。Macro 在展开期为每个静态调用实例生成独立变量，宏内 INTEG/DELAY/CachedValue 直接使用对应普通状态槽；不需要“运行时宏调用路径”或动态状态身份。直接和间接自递归在展开期拒绝。

## 10. 当前实施边界

INITIAL 已完成迁移，SAMPLE IF TRUE、PREVIOUS 和 REINITIAL 已实现。PREVIOUS 首参数必须绑定为模型变量，表达式、TIME 和 Dimension 不作为变量接受；XMILE 的 `PREVIOUS(SELF, initial)` 及由此形成的自反馈仍沿用当前仿真 SELF 拒绝边界，留待独立设计依赖断环语义。状态宏已通过静态展开支持，并覆盖多调用点、嵌套、IF、数组和 Euler/RK4。Data 不作为 CachedValue；其独立类型、原始/派生序列和 NA 目标设计见 [Data 与 NA 目标设计](data-and-na.md)。

ArrayShift、ActiveInitial、DataSeries 和 QueueState 只确定分类，不提前实现或创建空壳类型。SAMPLE IF TRUE 使用 SDXorg/PySD 同模型参考；PySD 3.14.2 未实现 PREVIOUS/REINITIAL，因此后两者以 XMILE/Vensim 协议黄金结果、Euler/RK4 和数组回归验证，不伪造外部参考。

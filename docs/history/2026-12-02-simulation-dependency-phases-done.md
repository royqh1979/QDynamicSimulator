# 仿真依赖阶段与状态反馈重构计划

创建时间：2026-12-02 08:39:20 +0800

设计复审：2026-12-02 09:45:06 +0800

分层设计补充：2026-12-02 09:55:39 +0800

流水线职责补充：2026-12-02 10:02:24 +0800

分支：`refactor/simulation-dependency-phases`。

## 1. 复审说明

首轮已完成 IF 分支依赖诊断，并将 ACTIVE INITIAL + Delay 反馈归为 `unsupported-runtime-scheduling`。后续对照 Vensim 求值顺序、DelayNode 状态推进和完整参考序列后，确认该结论错误：

- ACTIVE INITIAL + SMOOTH 示例不需要同一 DT 重算 active；
- 固定“状态输出 → 当前代数 → 输入采样 → 状态推进”协议即可复现完整 PySD 序列，A、S 最大误差均为 0；
- 当前拒绝属于合法模型漏判，不是必须保留的功能边界；
- 只删除专门拒绝仍会落入变量级 `simultaneous-equations`，必须修正依赖表示，不能删掉诊断后宣告完成。

本计划以[状态函数依赖审计与静态执行图设计](../design/stateful-dependencies.md)为唯一目标模型。首轮文档中“DT 内重复求值”“active_for_rate”等解释全部作废；IF 的已完成规则不受该修正影响。

## 2. 目标与范围

在不引入运行期动态调度器、隐式求解器或通用时间展开 DAG 的前提下：

1. 用统一静态规格描述每个函数的输出类别和每个参数的读取阶段。
2. 分开 Initialization、当前输出 Evaluation、每阶段 Rate/采样和完整 DT Commit。
3. 将 Delay 的状态输出与输入采样拆成编译期固定任务，保证 Euler 和 RK4 都读取正确阶段状态。
4. 修正 Delay、INITIAL/REINITIAL、PREVIOUS 的历史依赖，保留 FORCST/TREND、SAMPLE IF TRUE 的当前代数依赖。
5. 删除 ACTIVE INITIAL + Delay 的专门误拒及不再使用的语法依赖表，不保留新旧两套依赖编译路径。
6. 使用统一前端和基础依赖分析；只有静态规格标记 `requiresSplitScheduling` 的节点存在时，才在最终拓扑与环诊断前进行高级图细化。两条路径共享拓扑和诊断，不建立两个完整分析器。
7. 保持 IF 分支集合不同即拒绝的既定边界，不加入常量条件折叠或复杂表达式语义推导。

## 3. 非目标

- 运行期动态拓扑、按数值选择执行顺序、DT 内 ACTIVE INITIAL 重算框架。
- 隐式联立求解、编译期通用常量求值、IF 条件优化。
- 新增 FormulaNodeKind、改变 Delay/CachedValue/IntegratedState 的状态存储分类。
- ArrayShift、DataSeries、Queue/Conveyor、外部 Data、SINTEG 等未实现函数。
- 与依赖协议无关的求值器、数组布局或性能重构。

## 4. 不变量

1. 初始化和运行期分别诊断；运行期历史反馈不能放行初始化环。
2. StoredState 的状态输入不构成当前输出的隐式代数依赖，但输入采样顺序必须显式保留。
3. Algebraic 输出即使使用内部状态，也不能据此删除当前 input 边。
4. 每个 RK 阶段发布该阶段状态，不使用上一阶段变量值冒充当前 Delay 输出。
5. 每个参数在其阶段只求值一次；输出与采样不得分别读取随机 delayTime 或重复产生副作用。
6. Causes 保留语义引用，执行图只包含对应阶段任务边，两者不混用。
7. Plan 编译后不可变；Run 不建图、不查函数名、不重排任务。
8. 基础分析不得先拒绝可由高级细化处理的反馈；高级细化必须位于最终拓扑与环诊断之前。
9. 含拆分节点的非循环模型也使用同一高级执行协议，禁止按是否有环选择两套 Delay 求值方式。
10. 非循环模型数值、欧拉/RK4 阶段语义和既有随机序列不得因重构改变。

## 5. 分阶段迁移

每个阶段独立完成实现、测试、profile、Release 后 Debug 全量回归和自我审核，然后停止等待用户评审。未经明确批准不提交、合并或推送，不自动进入下一项。

### 阶段 0：审计与设计

- 完成全状态函数依赖矩阵、统一元数据和任务图设计。
- 修正 active-initial、simulation、stateful-functions 和 roadmap 中已被证伪的边界。
- 保留首轮 profile 作为旧实现记录，但明确其“循环必须拒绝”结论已作废。

本阶段只改文档。

### 阶段 1：统一静态依赖规格

- 在函数注册体系中加入 `FunctionDependencySpec`，由 FunctionSignature 直接引用，不增加字符串二次查询。
- 在规格中登记 `requiresSplitScheduling`；宏展开后的 AST 绑定时收集功能标志，不额外扫描原始 Document。
- 按数据契约建立统一流水线：MacroExpander → Optimizer → 绑定 → DependencyAnalyzer → 可选高级图细化 → ExecutionScheduler → Plan 总装。名称来自职责，不为预定类名机械拆类或增加空壳。
- 绑定阶段输出 Bound AST、StateSlot/布局、状态计划、直接引用/输出生产者和功能标志；DependencyAnalyzer 复用这些事实，不再按 nameKey 查模型对象，也不负责最终拓扑。
- 建立共享的基础依赖分析、最终拓扑与诊断入口；无拆分节点时直接生成变量任务，有拆分节点时先进行高级图细化，基础分析不得提前报环。
- `compileSimulation()` 只编排阶段和传递结果；移除 SimulationCompiler 中绑定、阶段依赖分析、图细化与调度混在同一对象内的旧路径。
- 用规格表达现有普通函数、ACTIVE INITIAL、INTEG、FORCST/TREND 的阶段行为，替换编译器中的函数名/FunctionId 分散判断。
- 此阶段保留尚未迁移的 Delay 专门诊断，避免把“元数据已建表”误当作“反馈已支持”。
- 增加注册完整性、别名、参数个数和嵌套阶段测试；现有输出保持不变。
- 删除被替代的旧 DependencyPhase 分支，不保留并行查询表。

### 阶段 2：CachedValue 依赖修正

- INITIAL/REINITIAL：input 仅 Initialization。
- PREVIOUS：input 仅 Commit，initial 仅 Initialization；整步提交仍使用现有 `advancePreviousValues()`。
- SAMPLE IF TRUE：condition/input 保持当前代数依赖，initial 仅 Initialization。
- 增加 INITIAL 与 ACTIVE INITIAL 组合的运行期假环、PREVIOUS 直接/间接反馈、真正初始化环和 SAMPLE IF TRUE 真代数环测试。
- 验证条件短路调用、数组、Euler/RK4 和整步提交次数。

### 阶段 3：Delay 输出/采样任务拆分

- DelayNode 普通求值只读取当前阶段状态；Rate 参数由独立采样任务读取。
- 高级图细化在统一拓扑前拆分状态输出与采样任务；SimulationPlan 形成包含 EvaluateVariable 和 SampleStateInput 的固定任务顺序，Delay rates 仍在全部采样后计算。
- 非循环 Delay 模型同样执行拆分协议，不根据是否成环切换运行方式。
- Material delayTime 的当前输出与 Rate 共用同次求值；Information/Fixed 按审计表处理参数阶段。
- 支持同变量多个/嵌套 Delay 调用和 DELAYP 输出参数，不按 owner 猜测唯一状态。
- 删除 `hasDelayFeedback()`、Delay 专用依赖表和 `unsupported-runtime-scheduling` 误拒；保留通用当前代数环诊断。
- 将 `activeInitialCircularModel` 从“期待拒绝”改为 Vensim/PySD 全变量、全时刻一致性测试，不移除原场景。
- 增加普通 Delay 非循环、直接/间接反馈、可变时间、离散输出、数组和 RK4 阶段状态测试。

### 阶段 4：清理、全量验证与性能审查

- 搜索并删除旧阶段枚举、旧拓扑跳过假设、重复依赖表和兼容入口。
- 更新正式设计、测试说明、NEWS 和 profile；history 记录实际迁移结果。
- 运行 Release 后 Debug 的 all-test-targets 与 CTest；涉及 XMILE 导入行为时显式开启完整 corpus。
- 复测无状态、Stock/INTEG、Delay、CachedValue、随机输入和数组 profile。
- 记录编译/运行耗时、任务数、参数读取次数、分配和 checksum，重点检查重复采样、重复 delayTime 求值和新增动态分派。
- 无热点证据不做额外性能优化；若需优化，另立性能计划。

## 6. 必测矩阵

### 合法静态反馈

- `A=ACTIVE INITIAL(S+TIME*SIN(TIME),1)`、`S=SMOOTH(A,0.5)`：完整参考序列。
- `A=PREVIOUS(B,0)`、`B=A+1`：输出依次为 A=`0,1,2…`，B=`1,2,3…`。
- `A=INITIAL(B)`、`B=ACTIVE INITIAL(A+1,0)`：初始化 A=B=0，运行期 A=0、B=1，不出现运行期假环。
- Stock/INTEG 既有反馈、Delay 直接和间接反馈、数组逐元素独立状态。

### 必须拒绝

- 纯当前代数环和真正初始化环。
- FORCST/TREND 当前 input 环、SAMPLE IF TRUE 当前输入环。
- Material Delay 经当前 delayTime 形成的当前代数环。
- IF 两分支依赖集合不同，包括数字 0/1 条件；本轮不改变该诊断。

### 阶段与副作用

- Euler 与 RK4 各阶段读取正确状态，离散 N/Fixed 在 DT 内冻结。
- Delay input、delayTime、initial、order 的读取次数符合规格。
- Delay 输入含随机表达式时保持固定种子可复现，不因输出/采样拆分多取随机数。
- PREVIOUS 只在完整 DT 提交，条件短路调用不丢失推进。
- 同一变量多个状态调用、宏展开调用和 DELAYP 主返回/管线输出一致。

### 分析分层

- 无拆分节点的模型只走基础路径；ACTIVE INITIAL、FORCST/TREND、SAMPLE IF TRUE 和随机函数本身不触发高级细化。
- 宏内 Delay 在展开绑定后正确设置高级标志；非循环与循环 Delay 使用相同执行协议。
- 简单/高级路径中的纯当前代数环诊断一致；高级可处理反馈不会在基础阶段提前报错。
- 绑定、DependencyAnalyzer、图细化和 ExecutionScheduler 分别有独立输入/输出测试；DependencyAnalyzer 不调用名称查找，调度器不重新解释函数协议。
- 端到端流水线验证阶段顺序、诊断传递和 Plan 所有权，compileSimulation 不保留绕过流水线的依赖收集旁路。
- Profile 分别记录两条路径的编译耗时和任务数，不以高级路径数据冒充普通模型开销。

## 7. 验收边界

- 审计表中每个已实现状态函数都有静态依赖规格及对应测试；未实现函数不创建空壳。
- ACTIVE INITIAL + SMOOTH 参考模型通过，不再返回 `unsupported-runtime-scheduling`。
- 只删除专门拒绝但没有任务图的情况不得视为完成。
- 非循环参考结果和 checksum 无回归，真实当前代数环仍被拒绝。
- 运行期没有图构建、名称查询、动态拓扑或 ACTIVE INITIAL 重算。
- Release 后 Debug 全量通过，profile 结论有调用次数和分阶段数据支撑。
- 完成后更新所有引用并将本计划标记为 `-done`；若放弃则标记 `-abandon`，不得保留错误权威设计。

## 8. 阶段 1 实施记录

- 设计文档提交为 `d259e38`；阶段 1 代码仍在当前分支等待审核，未合并、未推送。
- FunctionSignature 直接持有 FunctionDependencySpec；ACTIVE INITIAL、INTEG、FORCST/TREND 使用静态参数规则，Delay 登记 StoredState 与 `requiresSplitScheduling`。此阶段没有改变 Delay 的既有接收/拒绝行为。
- 原 SimulationCompiler 已按职责改为 SimulationBinder，不再收集阶段依赖。新 `DependencyAnalysis.cpp` 直接消费 Bound AST、EntityId 和输出生产者，生成 Initialization/Evaluation/Rate/Commit 与运行期并集；统一拓扑继续使用既有调度入口。
- BoundReferenceNode 增加绑定 EntityId。首次专项回归发现 Lookup 没有普通 StateSlot，槽位 0 曾被误映射为第一个变量并形成假环；改为使用绑定身份后，原 `lookupOperations` 场景恢复，新增独立身份回归，没有删除或放宽原测试。
- 新 `test-dependency-analysis` 覆盖静态注册、ACTIVE INITIAL 嵌套阶段、INTEG/FORCST/TREND、Lookup 身份、输出生产者、数组逐元素公式及宏内 Delay 标志，8/8 通过。
- 新 `profile-dependency-analysis` 同时测量完整编译和独立分析器，记录 split 标志、分阶段引用集合与 checksum。FORECAST 初次数据暴露 Initialization/Evaluation 重复补收 Rate，已消除该重复遍历并保持依赖集合不变。详细数据见 [依赖阶段与循环处理验证及 Profile](../profile/dependency-phases.md)。
- Release 后 Debug 均完成 all-test-targets 与 CTest，均为 19/19。未修改 XMILE 导入，因此本轮未开启 XMILE corpus 选项。
- 阶段 1 尚未实现 CachedValue 阶段修正、Delay 输出/采样拆分和 ACTIVE INITIAL + SMOOTH 合法反馈支持；这些仍属于后续独立阶段，不在本阶段宣称完成。

## 9. 阶段 2 实施记录

- INITIAL/REINITIAL input 改为仅 Initialization；PREVIOUS input 改为 Commit、initial 改为 Initialization；SAMPLE IF TRUE 保留 condition/input 的 Caller 依赖，initial 仅 Initialization。
- DependencyAnalysis 新增 Scheduling：Evaluation 与 Rate 进入每阶段拓扑，Commit 仅与 Scheduling 一起组成 Runtime/Causes。SimulationPlan::references 继续保留 PREVIOUS 的因果关系，不再用它构造当前期假环。
- 新测试覆盖 PREVIOUS 直接/间接反馈及 Euler/RK4、数组反馈、INITIAL/REINITIAL 与 ACTIVE INITIAL 组合、SAMPLE initial 组合，以及真正初始化环、代数环和 SAMPLE 当前输入环。SAMPLE 场景曾把 B 同时放在当前 input，按不折叠常量条件的既定边界应拒绝；随后保留同一反馈目的，将当前 input 改为常量，仅让 B 作为 initial，验证通过，没有放宽依赖规则。
- `test-dependency-analysis` 现为 10/10；原 `test-simulation` 47/47。Release 后 Debug 全量均为 19/19。
- Profile 验证 INITIAL 无运行期引用，PREVIOUS 为 Commit=1、Scheduling=0、Runtime/Causes=1，SAMPLE 保留当前输入。数据见 [依赖阶段与循环处理验证及 Profile](../profile/dependency-phases.md)。
- 本阶段未修改 Delay 输出/采样、Runner 状态提交或 XMILE 导入；ACTIVE INITIAL + SMOOTH 合法反馈仍待阶段 3。代码与阶段 1 一并未提交、未合并、未推送，等待审核。

## 10. 阶段 3 实施记录

- Delay 按 Material/Information/Fixed 及连续/离散协议登记参数阶段。input 进入 Rate，Material delayTime 保留当前输出与 Rate，Information/Fixed 按初始化或 Rate 处理，initial/order 仅初始化。
- DependencyAnalysis 按 Delay 调用点登记采样任务及初始化依赖；运行期可达但初始化公式未经过的 Delay 使用独立初始化任务。普通独立 Delay 不重复初始化。
- 高级图细化在统一拓扑前拆分变量求值与 SampleDelayInput。Stock/INTEG 继续使用既有状态协议，纯当前代数环仍返回 simultaneous-equations。ACTIVE INITIAL 专用 hasDelayFeedback、Delay 语法依赖表和 unsupported-runtime-scheduling 已删除。
- DelayNode 普通求值只读当前阶段状态；sample-only 只写输入/时间，不重复组装主返回、管线或输出数组。Material timeArgument 由先到任务求值并在当前 Run/阶段复用。初始化仍建立原 DelayState，显式 initial 不再无条件读取 input。
- 修复过程中保留了所有失败场景：ACTIVE INITIAL active 内 Delay 的独立初始化、Fixed 多阶槽位时间读取、smoothModel 显式 initial 的 Debug 先写后读断言。临时日志和 qFatal 插桩已在原场景通过后全部移除。
- `activeInitialCircularModel` 已从期待拒绝改为 Vensim/PySD 全变量、全时刻一致性，42/42 参考结果通过。SMOOTH 使用 `S'=2t·sin(t)`、DELAY1 使用 `D'=t` 的解析解验证 RK4；另覆盖 Material 当前 delayTime 真环、嵌套/多 Delay、初始化专用 Delay 和 DELAYP 输出目标。
- `test-dependency-analysis` 为 12/12；最终 Release 和 Debug 的 all-test-targets 与 CTest 均为 19/19。
- 初次 profile 发现采样重复组装输出导致数组分配增加，sample-only 修正后分配恢复基线。标量双任务运行仍有约 15–30% 开销，数组约 2%，未做相邻任务融合或其它运行期优化；详细原始数据和波动说明见 [依赖阶段与循环处理验证及 Profile](../profile/dependency-phases.md)。
- 阶段 3 尚未提交、合并或推送，等待用户评审。阶段 4 只做清理、全量验证和必要 profile，不把相邻任务融合默认为必做优化。

## 11. 阶段 4 清理与完成记录

- 已确认生产代码中不存在 SimulationCompiler、旧 DependencyPhase、hasDelayFeedback、旧引用容器或运行期融合 Hash/映射。统一路径为 SimulationBinder → DependencyAnalyzer → 按需高级图细化 → 相邻任务合并 → 固定 Plan。
- 最终 Runner 按任务直接执行普通变量、融合 Delay 和采样，不创建融合辅助容器。反馈、多个和嵌套 Delay 保持拆分，普通相邻单 Delay 使用 combined 执行。
- ACTIVE INITIAL + SMOOTH 的 Vensim/PySD 全序列、SMOOTH/DELAY1 RK4 解析解、PREVIOUS 反馈、普通 Delay、数组和 DELAYP 均通过。`test-dependency-analysis` 为 13/13，参考结果为 42/42。
- 最终标准 Release profile 已复核，material、information、数组和 ACTIVE INITIAL 的 checksum 与基线一致。详见 [依赖阶段与循环处理验证及 Profile](../profile/dependency-phases.md) 和 [Delay 输出/采样拆分性能回退分析](../profile/delay-task-split.md)。
- Release 后 Debug 的 all-test-targets 与 CTest 均为 19/19。临时基线 worktree、gprof/插桩构建及原始输出目录已清理，标准 Release/Debug 构建和正式文档/profile 保留。
- 依赖重构各阶段和性能优化均已完成。当前阶段 4 文档变更未提交，等待用户审核；没有遗留默认优化或功能扩展。

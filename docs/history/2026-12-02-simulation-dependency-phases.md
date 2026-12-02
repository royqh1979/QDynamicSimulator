# 仿真依赖阶段与循环处理整体设计计划

创建时间：2026-12-02 08:39:20（本地时间）

## 1. 目标

在不引入运行期动态调度器的前提下，明确初始化依赖、运行期依赖、历史依赖和 IF 分支依赖的统一处理规则。合法模型必须在编译期形成固定执行计划；需要按条件或数值改变执行顺序的模型在编译期明确拒绝。

本计划只处理依赖分类、诊断、测试和文档，不设计隐式求解器、通用时间展开 DAG、编译期常量求值或 DT 内重复求值框架。

## 2. 当前问题与证据

- 简单 `A->B` 依赖无法区分当前代数依赖和上一完整 DT 的历史依赖。
- ACTIVE INITIAL 的初始化/运行期公式不同，active eq 与 SMOOTH 形成循环时，单次拓扑排序无法同时满足 active 和 smooth 的参考序列。
- 实验日志显示：一种顺序使 active 使用旧 smooth，另一种顺序使 smooth 停止推进。ACTIVE INITIAL 普通功能已独立提交，循环场景不在该提交中宣称支持。
- 嵌套调用会覆盖外层 DependencyPhase。ACTIVE INITIAL 提交已改为每个参数编译后恢复外层阶段，避免 RuntimeOnly 被重置为 Both。
- 多词函数名必须以 `(` 作为调用边界，否则会把 `active initial variable` 等变量前缀误当函数；该修复已随 ACTIVE INITIAL 提交。
- 动态 IF 的 THEN/ELSE 可能有不同依赖集合。若允许分支相关依赖，保守并集可能改变静态环判断，引入分支图或运行期调度的复杂性。

## 3. 总体原则

1. 支持范围内的模型只使用编译期固定的初始化顺序、运行期顺序和状态提交协议，运行期不重排依赖。
2. 纯当前期代数环直接拒绝，不选择任意节点先算。
3. 只有协议明确的历史依赖可以断环；Stock/Delay/CachedValue/IntegratedState 按各自状态语义处理，不能统一标记为“有状态就跳过”。
4. 初始化图和运行期图分别构建、分别诊断、分别生成顺序。初始化合法不代表运行期合法。
5. 不做编译期常量求值、IF 条件折叠或复杂表达式语义推导；依赖分析只复用现有 AST 引用遍历和函数协议，不推断表达式的动态行为。
6. 需要 DT 内重复求值、分支相关依赖、动态拓扑或隐式求解的模型统一归入第三类，当前明确不支持。
7. 优先复用现有 DependencyPhase、SimulationPlan 和状态计划，不另建通用时间图框架或平行调度模型。

## 4. 三类模型及处理

### 4.1 静态期明确拒绝

- 当前期纯代数环：A 与 B 都只读取对方当前值。
- 初始化图存在环：初始化时没有上一 DT 状态可读。
- ACTIVE INITIAL 的 initial eq 形成初始化环。
- 静态宏直接或间接递归。
- 需要未实现阶段语义、隐式求解器或运行时宏状态的模型。

诊断继续使用 `simultaneous-equations`、`simultaneous-initial-equations` 和现有专用错误码，不把确定错误改写成警告。

### 4.2 静态期明确处理

- 普通无环公式依赖。
- 初始化/运行期参数可分离的函数，例如 ACTIVE INITIAL 和 INTEG。
- 明确读取上一完整 DT 或既定阶段状态的 Stock、Delay、CachedValue、IntegratedState。
- 静态展开后的宏、别名和纯表达式优化，重新基于展开结果构图。
- THEN 与 ELSE 依赖集合完全相同的 IF：使用该集合构建普通 DAG，再做环检查。

历史反馈只跳过协议规定的当前期历史边，不删除状态本身的更新、读取和提交责任。初始化、Euler/RK 中间阶段、完整 DT 提交和 Run 采样继续复用现有状态协议。

### 4.3 静态期无法形成固定执行计划，当前明确不支持

- ACTIVE INITIAL 的 active eq 与 SMOOTH 等状态函数形成需要 DT 内重复求值或改变顺序的循环。
- 必须根据运行期条件、数值或历史结果决定执行顺序的模型。
- THEN 与 ELSE 依赖集合不同的 IF，即使两个分支各自无环，也不进行分支图选择、常量折叠或运行期尝试。
- 只有部分分支会出现非法循环的 IF：不依据“该分支可能不执行”放行。
- 需要隐式联立求解、动态子模型或运行期宏调用的模型。

其中 IF 使用专门诊断 `unsupported-conditional-dependencies`，表示当前协议不支持，而不是断言模型数学上必然错误。其它需要动态调度的情况使用 `unsupported-runtime-scheduling`。

## 5. IF 的统一规则

1. 复用现有 AST 引用遍历，分别收集 THEN 和 ELSE 的语法依赖集合，不新增第二套语义分析器。
2. 不分析分支可达性、条件真假、表达式副作用、函数纯度、变量变化趋势或运行期值域。
3. 条件本身的引用仍按普通依赖处理；两个集合相同则使用该集合，不同则返回 `unsupported-conditional-dependencies`。
4. 即使条件写成数字 0 或 1，也执行同一规则，不在依赖编译阶段选择分支；未来可选的字面条件消除必须作为独立优化器阶段，并在优化后重新验证执行计划。
5. 集合相同后，初始化图和运行期图仍按各自阶段检查，不能用 IF 绕过其它限制。

该规则是有意的功能边界，避免引入分支依赖分析器和运行期调度器。

## 6. ACTIVE INITIAL + SMOOTH 示例结论

参考结果表明，active 在同一 DT 内可能需要先为 smooth 的状态推进提供输入，再在 smooth 更新后求 active 输出。单次拓扑排序不能表达这一过程。

因此：

- `active_initial` 普通初始化模型继续支持；
- `active_initial_circular` 当前应得到明确的 `unsupported-runtime-scheduling`，而不是用任意状态跳过得到不同数值；
- 不把 Delay 一律加入 IntegratedState 断环集合，也不改变现有拓扑跳过规则；
- 不为该场景单独增加 active 重算特判。若将来确有需要，应另立 DT 内重复求值和状态提交协议评审。

## 7. 目标结构与迁移步骤

保持现有对象职责：

```text
SimulationCompiler
├─ 初始化依赖图：初始化专用引用与顺序
├─ 运行期依赖图：当前代数依赖、协议允许的历史依赖与顺序
└─ 既有状态计划：状态读取、更新、阶段推进与提交
```

实施顺序：

1. 固化上述协议和第三类测试场景，补充 IF 相同/不同依赖、ACTIVE INITIAL+SMOOTH、初始化环和普通历史反馈。
2. 在依赖收集阶段实现 IF 分支集合比较和专门诊断；现有普通 DAG 拓扑不改成动态调度。
3. 为 ACTIVE INITIAL+SMOOTH 增加明确拒绝测试，不加入 Delay 断环实验，不修改现有状态推进。
4. 更新 simulation、stateful-functions、active-initial 和本计划引用，清理所有实验性日志与插桩。
5. 运行 Release 后 Debug 全量回归和既有仿真/内置函数 profile，确认无新增运行期图构建、排序或重算。
6. 自我审核后停止，等待用户评审；只有获得明确批准才提交、合并或推送。

## 8. 必测矩阵

- 普通无环 DAG 和纯当前期代数环。
- Stock 历史反馈、初始化环、运行期非法环。
- ACTIVE INITIAL 普通模型、初始化环和 active/smooth 动态调度拒绝。
- IF 两分支依赖相同：接受；依赖不同：拒绝，包括两个分支都无环以及条件为数字常量。
- IF 只有一个分支包含环：仍拒绝。
- 嵌套 ACTIVE INITIAL/SMOOTH 参数：外层 DependencyPhase 不被覆盖。
- 现有 Delay、CachedValue、IntegratedState、宏、Euler/RK4 和持久化回归。

## 9. 性能与验收边界

- 编译成功后运行期不创建依赖图、不按条件重排公式、不增加 DT 内重复求值。
- 保留编译/运行分阶段 profile、checksum、状态数和现有执行顺序对照。
- Release 后 Debug 的 all-test-targets 与 CTest 必须通过；若系统剪贴板被其它程序占用，单独记录该环境失败，不修改业务代码掩盖。
- 循环场景的参考输出只用于证明当前不应调度执行，不得用不同执行顺序的数值冒充 Vensim 一致性。

## 10. 实施记录（首轮）

- 已完成 IF 语法依赖集合比较及 `unsupported-conditional-dependencies`，不做数字条件特判或复杂语义推导。
- 已在编译前建立 Delay 变量及语法依赖表，对 ACTIVE INITIAL 经 Delay 变量反馈到自身的场景返回 `unsupported-runtime-scheduling`；普通非循环 Delay 保持支持。
- 首轮全量回归发现旧测试期待运行期失败，已按新协议改为编译期诊断，保留原场景。最终 Release、Debug 均为 18/18。
- `simulation_compile` 两轮为 5.3738 / 5.7117 µs，运行期没有动态依赖调度。详细记录见 [依赖阶段与循环处理 Profile](../profile/dependency-phases.md)。
- 尚未提交或合并，等待用户评审；本计划暂不标记完成。

## 11. 非目标

- 编译期常量求值、IF 条件折叠、复杂表达式语义推导和分支相关执行计划。
- 运行期动态拓扑、隐式求解器、通用时间展开 DAG、DT 内重复求值框架。
- 改变现有 Stock/Delay/CachedValue/IntegratedState 状态协议或引入平行调度层。
- Data/NA、外部数据、Queue/Conveyor 和财务历史函数。

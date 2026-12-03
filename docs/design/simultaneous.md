# SIMULTANEOUS 迭代任务组设计

状态：已实现，双配置全量回归为 28/28；性能见 [SIMULTANEOUS Profile](../profile/simultaneous.md)。本文只覆盖 SIMULTANEOUS；FIND ZERO 的向量求根、Broyden 工作区和参数协议另行设计。

## 1. 官方语义与证据边界

[SIMULTANEOUS](https://www.vensim.com/documentation/fn_simultaneous.html) 和[迭代说明](https://www.vensim.com/documentation/simultaneousiterative.html)明确：

```text
variable = SIMULTANEOUS(simeqn, initval)
```

- SIMULTANEOUS 必须是右侧第一个、定义整个变量的函数。
- 变量可直接或间接依赖右侧，中间不能有 Level。
- 初始时间先使用 initval，再迭代整个环，直到环内变量不再显著变化。
- 后续时间从上一时间步的值开始迭代。
- initval 本身不能包含 simultaneous equations。
- 不保证收敛；失败时发出警告，并使用中间变量值。
- 间接环以及 pseudo integration step 可用于改善收敛。

资料没有给出收敛阈值、最大迭代次数或逐次迭代序列。项目需要明确选择自己的数值参数，不能宣称与 Vensim 内部实现逐次一致。PySD 3.14.2 源码未找到 SIMULTANEOUS 实现，官方样例也没有输出文件；数值验收使用可解析或独立计算的不动点，不伪造外部参考。

## 2. 不是普通函数或单节点缓存

SIMULTANEOUS 的核心是**反复执行一个代数任务组**。例如：

```text
x = SIMULTANEOUS(y + 1, 0)
y = x * 0.5
```

若只重复求值 x，y 永远不变，无法得到 `x=2, y=1`。因此必须：

1. 编译期找到当前代数图中的强连通分量（SCC）；
2. SCC 内至少有一个合法 SIMULTANEOUS owner，才允许形成迭代组；
3. 每次迭代执行组内全部普通公式和 SIMULTANEOUS 的第一参数；
4. 没有 SIMULTANEOUS 的环继续使用现有 `simultaneous-equations` / `simultaneous-initial-equations`；
5. 不把 SIMULTANEOUS 归入 CachedValue、Delay 或普通 BuiltinCall，也不增加 FormulaNodeKind。

新增绑定节点和计划属于本设计评审项：

```text
SimultaneousNode : BoundCallNode
└─ group           所属编译期组下标，供执行校验

SimultaneousGroupPlan
├─ initializationTasks 初始化组任务
├─ evaluationTasks     每个 Euler/RK 阶段的组任务
├─ drivers             含 SIMULTANEOUS 的变量 StateSlot
└─ observed            需要检查收敛的组内变量 StateSlot
```

`FunctionStateKind::Simultaneous` 只用于正确的绑定分派，不借用其它状态的依赖语义。函数签名使用两参数、`outputCount=0`、不可普通内联；第一参数是 Caller，第二参数是 Initialization。

## 3. 编译流水线

```text
DataCompiler / ExternalDataLoader
  ↓
MacroExpander → Optimizer
  ↓
Binder
  ├─ 校验 SIMULTANEOUS 必须位于整个公式根部
  ├─ 建立 SimultaneousNode、owner 和标量状态布局
  └─ 诊断嵌套求解、数组、随机和副作用调用
  ↓
DependencyAnalyzer：第一参数 Caller，initval Initialization
  ↓
ExecutionScheduler
  ├─ 普通无环部分沿用现有拓扑任务
  ├─ SCC 无 SIMULTANEOUS：保持现有错误
  └─ SCC 有 SIMULTANEOUS：生成固定 SimultaneousGroupPlan
  ↓
SimulationPlan
```

约束：

- SIMULTANEOUS 必须直接定义整个变量；`x=SIMULTANEOUS(...)+1`、条件分支内、输出参数或任意嵌套调用均拒绝。
- 宏必须先静态展开，再识别 owner 和 SCC；每个展开实例有独立组/驱动状态。
- 一个 SCC 可以有多个 driver；每个 driver 都有自己的 initval。非 driver 的组内变量每轮照常重算。
- initval 中不得形成任何 simultaneous 求解或引用尚未确定的组内迭代值；组外普通初始化依赖照常拓扑排序。
- 同一变量不能拥有多个 SIMULTANEOUS 调用，嵌套 SIMULTANEOUS 组不展开成运行期递归求解。
- 首版只支持标量组。数组 owner 或数组中间变量明确拒绝，不把逐元素迭代伪装成整体标量。
- IF 两分支依赖不同仍遵守现有静态诊断，不为求解器增加条件选图。
- 环内禁止随机函数、外部加载函数、带输出参数的副作用调用以及需要采样/提交的状态写入。只读当前阶段状态是否允许需逐类审计；首版遇到状态函数一律拒绝，避免多次推进。
- 普通纯函数、Lookup、TIME/DT、Data 查询只读同一阶段不可变输入，可以重复求值。

组内顺序必须在编译期固定。组外依赖先完成；组内只断开指向 driver 的反馈边，再对剩余关系拓扑排序，保留普通中间变量之间的依赖顺序。不得直接使用 SCC 的 DFS 完成顺序，否则首轮可能读取尚未计算的中间变量。每轮不重新建图，也不按哈希遍历顺序执行。非唯一解和收敛路径可能受顺序影响，因此该顺序是执行协议的一部分。

## 4. 初始化、Euler/RK4 与提交

### 4.1 状态属于 Run，不属于共享 Plan

```text
SimultaneousRunState（每个 Run）
├─ previousTime[group][observed]  RK4 专用的上一 DT 全部组内变量快照
├─ previousPass[group][item]      上一轮迭代的观察值
└─ warnings / iterationCount      当前组诊断和 profile 计数
```

Plan 只保存固定任务和槽位；不同 Run 不共享快照或工作区。previousTime 只在 RK4 中按组大小分配，Euler 不分配。迭代中不创建 AST、QHash 或任务容器。

### 4.2 初始化

1. 组外初始化依赖先完成。
2. 对每个 driver 只求值一次 initval，并写入当前 ValueArena。
3. 按 initializationTasks 迭代组内公式。
4. 收敛或达到上限后，当前组内值直接保留在 ValueArena，供下一 DT 使用。
5. initval 在后续 Euler/RK4 阶段不再求值。

### 4.3 每个 Euler/RK4 阶段

1. Euler 直接使用 ValueArena 中保留的上一 DT 组内值，不创建快照。
2. RK4 在每个 DT 的当前点求解之前，把全部 observed 的当前值保存到 previousTime；此时它们仍是上一 DT 的解。当前点随后直接迭代更新 ValueArena。
3. 每个 RK4 中间阶段先从 previousTime 恢复全部组内变量，再迭代；不是继承当前点或上一中间阶段的解。下一 DT 开始时用新值覆盖 previousTime，无需单独 accepted 提交。
4. 按 evaluationTasks 执行完整组，比较本轮与上一轮观察值，未收敛则继续完整组迭代。
5. 取消、失败或中断只影响当前工作区和本次 Run，不修改历史 Run。

SIMULTANEOUS 节点在普通独立 Evaluator 调用中明确报错。只有组执行上下文才允许其第一参数参与求值，第二参数由初始化协议处理；不能通过普通 `builtin()` 把第一参数只求值一次。

## 5. 收敛、失败与取消

首版采用公开的实现参数，而非假称官方常数：

```text
absoluteTolerance = 1e-10
relativeTolerance = 1e-9
maximumIterations = 1000
```

这些值集中在协议定义处，不散布 magic number；未来有证据或真实需求时再决定是否进入 SimulationSettings。

对每个 observed 标量：

```text
abs(current - previous) <= absoluteTolerance
    + relativeTolerance * max(abs(current), abs(previous))
```

- 所有 observed 均满足才收敛。
- NA、NaN 或无穷无法参与可靠收敛判断，立即报告未收敛警告，不继续无意义迭代。
- 达到 maximumIterations 后发出 `simultaneous-not-converged` Warning，保留最后一次中间值；Run 仍可为 Completed，符合官方“警告并使用中间值”。
- 普通公式求值错误仍按现有错误路径失败；不能把所有错误都伪装成不收敛。
- 每轮检查取消；取消返回 Cancelled，不发布当前组为已接受状态。
- 警告包含可定位的 driver EntityId、迭代次数和当前时间，历史 Run 保存警告与最终使用的中间值。

## 6. 与现有任务执行器的边界

`SimulationTaskKind` 增加 SolveSimultaneous，任务通过明确 group 下标引用 Plan；不复用 Delay 的 `delay` 字段表达组编号。初始化任务和运行期任务均调用同一组执行内核，但分别使用自己的任务列表。

- 普通 EvaluateVariable、Delay 采样、Stock/INTEG 和 Commit 协议保持不变。
- 没有 SIMULTANEOUS 的模型不创建组、不增加运行期任务或状态区。
- 组内普通变量通过现有 evaluateVariable 执行，不能复制一套公式求值器。
- DependencyAnalyzer 保留第一参数的语义 Causes；把环变成迭代组不等于删除模型因果关系。
- 历史 Run 只保存输出和警告，不持有 Plan、AST 或工作区指针。

## 7. 正确性验证

至少需要：

1. 直接不动点：`x=SIMULTANEOUS(x/2+1, 0)` 收敛到 2。
2. 间接环：`x=SIMULTANEOUS(y+1, 0)`、`y=x*0.5` 收敛到 `x=2, y=1`，证明普通中间变量会重复求值。
3. 多个独立组、一个组多个 driver、宏展开实例及组外依赖顺序。
4. 初始化使用 initval，后续从上一完整 DT 的接受值开始；用调用计数或专门场景证明不是每次重置 initval，也不是继承 RK4 中间阶段。
5. Euler/RK4 的解析不动点一致，短末步、取消和历史 Run 不变。
6. 不收敛时 Completed + Warning + 中间值；普通求值错误仍为 Failed。
7. 无 SIMULTANEOUS 环保持原诊断；嵌套、非根部、数组、随机、状态写入和非法 initval 均拒绝。
8. 官方 SIMULTANEOUS.mdl 能导入并运行，使用独立不动点计算校验；不宣称存在官方输出文件或 PySD 参考。

## 8. Profile 与验收

建立独立 profile，记录：

- 编译和 Run 分阶段耗时；
- 每组迭代次数、公式求值次数和警告数；
- previousTime/previousPass 分配次数，确认 Euler 不分配 previousTime；
- 直接/间接组与等价无环模型的 checksum；
- 无 SIMULTANEOUS 模型的基础标量/数组 INTEG 对照。

不得只报告总耗时。若基础标量或数组 INTEG 出现超过 3% 的稳定回退，暂停后续工作并分析。功能完成后依次执行专项测试、可重复 Release profile、Release 后 Debug 全量回归和自我审核，再停止等待评审。

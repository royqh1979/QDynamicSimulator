# 宏编译期静态展开重构计划

创建时间：2026-11-30 20:55:02 +0800

分支：`refactor/static-macro-expansion`。

## 1. 设计证据与目标

Vensim 文档明确描述宏展开、内部变量生成及唯一命名；PySD 对自递归在对象初始化阶段直接溢出。当前运行时 MacroCallNode/Frame 体系既不符合普通宏展开语义，也无法合理定义带状态宏。继续为它增加动态状态身份只会形成第二套不兼容模型。

目标是：**Document 中的宏定义只作为源码和持久化表示；所有执行路径先完成静态展开，ExpandedModel 不再包含宏调用。**直接和间接自递归在编译期明确拒绝，不保留运行时递归兼容层。

## 2. 唯一权威与对象边界

### 源 Document

- 保留 MacroDefinition、MacroEquation、默认参数、输出声明、SourceSpan 和原始 AST，供编辑、分析及 MDL/QDS 读写。
- 静态展开不修改源 Document、源 ID、源 modelRevision 或持久化内容。

### 展开执行模型（不是 Document）

- 每次编译由源 Document 生成独立的展开执行模型，Plan 自持有展开后的公式 AST、变量元数据、StateSlot、数组布局、依赖关系和状态计划。Runner 直接查询 Plan 的展开变量表，不再需要完整展开 Document。
- 每个静态调用实例生成唯一 EntityId/nameKey/displayName，采用 Vensim 风格的 `#调用方>宏名#` 形式，并在重名时增加确定性的数字后缀。
- 宏参数、主返回、内部变量和输出都有明确的展开变量及公式。数组继承调用方布局，数组元素各自拥有状态。
- LookupDefinition 和 Dimension 的必要不可变定义也复制进 Plan，避免重新引入源 Document 生命周期依赖。
- 展开执行模型不包含 MacroDefinition 或 MacroCallNode，不再发生二次宏展开。

### 执行与通用求值

- `compileSimulation()` 返回的 Plan 拥有完整展开执行模型；`SimulationRunner` 改为只接收 Plan。
- SimulationRunRequest 不再额外保存用于执行的 Document。
- Plan 保存源 Document 的 `simulationRevision` 供计划失效判断；Run 保存同一源修订号作为 `modelRevision` 供过期判断。展开生成的变量 ID、StateSlot 和 nameKey 只承担执行期身份，不代替源模型修订号。
- Run 只保存不可变结果、RunVariableInfo、nameKey 原因列表和 nameKey→StateSlot，不持有 Document 或 EntityId 映射。
- 通用公式求值也必须先展开，不能继续调用运行时 MacroReader。测试及调用点统一迁移，不保留“Simulation 静态展开、通用求值运行时调用”两套语义。

## 3. 展开规则

### 调用实例与状态布局

- 编译期按静态调用树展开。每次顶层调用有独立实例，每个嵌套调用有独立的静态实例，不按宏定义共享。
- 宏内部 INTEG/DELAY/SMOOTH/PREVIOUS 等直接生成普通状态节点和状态槽，复用现有 IntegratedState/Delay/CachedValue 协议。
- IF 只控制公式分支，不改变实例归属；实例在展开期已经存在，不因分支未执行而消失。
- 同一调用点在一个 Run 中多次执行时继续使用同一状态，不重新初始化。

### 参数

- 每个实参生成一个参数变量及公式，保证实参只求值一次，不进行文本替换或重复执行。
- 缺失实参使用默认表达式；默认表达式可以引用已展开的前序参数。
- 参数引用在 AST 中替换为对应展开变量引用，不生成运行时 MacroParameter/ValueSlot。

### 主返回与内部变量

- 主返回生成实例结果变量，父公式中的宏调用替换为该变量引用。
- 普通内部变量生成独立实例变量，参与同一依赖 DAG。主返回不作为可写输出目标。
- 使用 AST 克隆和语义替换，不做字符串替换，也不通过重新序列化/解析公式绕路。必要时为展开 Document 增加直接设置 Formula 的内部接口。

### 输出

- 输出方程直接绑定到调用方目标变量，保持输出声明顺序和重复写入诊断。
- 输出目标可以是模型变量或 caller 的展开局部变量；输出生产关系进入依赖图。
- 嵌套输出转发直接映射到最终展开目标，不需要 OutputReferenceStack、MacroOutput 或 caller Frame。
- 重复输出目标、嵌套与自身重复写入、参数或主返回作为非法目标继续明确失败。

## 4. 删除项

完成迁移后删除所有不再使用的运行时宏结构，不保留兼容入口：

- MacroCallNode、CallTargetKind::Macro、CompiledMacroDefinition 和运行时 invokeMacro 路径；
- MacroReader、MacroEvaluation、makeMacroReader 及直接/间接运行时递归；
- ReferenceTargetKind::MacroParameter/MacroLocal、LocalReferenceNode 及 OutputTargetKind::MacroLocal；
- 运行时宏 Frame、宏局部 ValueSlot、局部 ValueArena 容量和 macroExecutionOrder；
- 仅为运行时宏服务的 outputPosition、entrySlot、局部 DAG 和输出位置表。

Delay/CachedValue/IntegratedState 的 ModelVariable 输出目标和现有普通公式求值保留。ValueArena/ExecutionStack 是否还有其它真实使用者必须重新审计；没有用途的部分直接删除，不为保留而保留。

## 5. 编译阶段与实施步骤

编译分为三个明确阶段，不在展开阶段处理运行期地址：

1. **静态展开**：展开宏调用树，为每个调用实例生成唯一变量身份和公式 AST，只处理源码语义、参数和输出关系；源 Document 不变。
2. **变量及状态布局**：分配普通变量 StateSlot、数组布局和 INTEG/DELAY/CachedValue 状态槽，建立变量身份到槽位的映射并生成依赖关系和执行顺序。
3. **AST 绑定与执行**：把展开 AST 中的变量引用替换为 StateSlot，运行时只按槽位访问 ValueArena。裸地址属于具体 Run 和 RK 阶段，不写入共享 AST。

按上述阶段实施：

1. **展开器与执行模型接口**：实现递归检测、静态调用树展开、唯一实例 ID/nameKey 和 AST 克隆。
2. **Plan/Runner 所有权迁移**：Plan 自持有展开执行模型、变量表和状态布局，SimulationRunner/Request/全部测试和 profile 改为只使用 Plan。
3. **局部变量、输出与状态统一迁移**：在同一实现和验收阶段覆盖默认参数、主返回、内部变量及依赖、输出目标和嵌套输出，以及 INTEG/SMOOTH/DELAY 等持久状态；用 VSMOOTH 验证多调用点、嵌套、IF、数组和 Euler/RK4 的状态独立性。删除运行时宏依赖通道及 `unsupported-stateful-macro` 限制，保留非法嵌套/位置诊断。
4. **通用求值迁移**：通用测试和调用点先展开再求值，删除 MacroReader/invokeMacro 及所有旧运行时宏结构。
5. **清理与文档**：删除所有旧类型和兼容路径，更新 call-resolution、formula-analysis、simulation、stateful-functions、NEWS 和本计划。
7. **验收后停止**：不自动提交、合并、推送或开始下一项功能。

## 6. 测试与验证

- 纯宏、默认参数、前参、主返回、内部变量、多个输出及输出顺序。
- 同一宏在两个调用点状态独立；嵌套 B/A、F/C/D/E 静态调用树状态不串联。
- VSMOOTH 初始值和连续推进、DELAY/INTEG 展开、IF 未触达分支、数组元素独立状态、Euler/RK4。
- 实参和随机表达式只求值一次；共享中间值不重复计算。
- 参数/主返回非法输出目标、重复输出目标、嵌套重复写入、未知宏和参数个数错误。
- 直接/间接自递归均在编译期报告 `recursive-macro`，不进入运行时。
- 源 Document、宏定义和持久化不变；Plan 自持有 ExpandedModel，Runner 只使用 Plan，移动 Plan 后内部引用仍有效。
- 现有无宏公式、Lookup、Delay、Stock/Flow、数组、错误和取消行为不回退。

## 7. 性能与验收边界

- 复用 output-parameters、macro/state/delay 及全量 profile，记录展开编译时间和运行时间，不只记录总耗时。
- 对照静态展开前后的分配次数、生成变量数、checksum 和状态独立性；检查是否重复展开、重复克隆或重复名称查找。
- Release 后 Debug 构建 `all-test-targets all-profile-targets`，CTest 全部通过，`git diff --check` 无错误。
- 若展开编译成本明显增加，先审查重复遍历和分配；若运行性能变化，不把编译期简化误称为运行期优化。

## 8. 实施与 profile 记录（2026-11-30 22:52:14 +0800）

- 原始模型回归的根因是展开器重新分配原始 EntityId，却保留 Flow 原始端点。现改为原始变量保持 EntityId/nameKey，仅生成变量使用新 ID；普通 Stock/Flow、数组和 Euler/RK4 已恢复。
- 执行依赖与源模型 Causes 分开保存：拓扑使用展开变量，原始宏调用的公开原因列表保留源级传递依赖；普通 INTEG 继续使用编译器的初始化/运行期分阶段依赖。
- PySD 3.14.2 基准保存在 `tests/data/static-macro-states.mdl` 和 `tests/reference/generate_static_macro_states.py`。两个独立 VSMOOTH、嵌套三分支、IF、数组、INITIAL 和 SAMPLE IF TRUE 均通过端到端 CSV 比较。PySD 宏内 DELAY1 存在生成代码 `time_step` 未定义问题，带输出宏调用也无法解析；DELAY1 使用同参数非宏 PySD 结果，输出宏保留 QDS 语义测试，不声称这些场景由 PySD 验证。
- 旧 MacroCallNode、MacroReader、宏 Frame、LocalReference、局部 ValueSlot 和输出引用已删除。ExecutionStack 只保留直接 Value 参数，ValueArena 只保留固定全局状态区。Release 全量 CTest 18/18 通过。
- 首轮 profile 中，`profile-formula 1000` 的 macro_expansion 为 1093.33 µs/源公式，macro_nested_expansion 为 3650.56 µs/源公式。代码审查确认 `appendVariable()` 每追加一个变量都调用全量 `reindex()`，造成展开变量数平方级的重复遍历。
- 修正方案：原始变量在追加时直接写入最终 EntityId/nameKey，新变量追加后只登记该项索引；整数下标不受 vector 扩容影响。构造结束仍可保留一次全表校验/重建，不在每次追加时重建。语义、变量顺序、ID、名称及 AST 不变。修正后重复同一 profile，并再次执行全量回归。

### 增量索引修正结果

`appendVariable()` 已改为只插入新变量的 ID/nameKey 索引项，原始变量在登记前写入最终身份；StateSlot/ArrayLayout 仍在展开后统一分配。三轮 `profile-formula 1000`：

| 指标 | 修改前 µs/源公式 | 修改后三轮 µs/源公式 | 修改后均值 |
| --- | ---: | --- | ---: |
| macro_expansion | 1093.33 | 2.3871 / 2.4925 / 3.1752 | 2.6849 |
| macro_nested_expansion | 3650.56 | 5.9507 / 5.8330 / 5.7918 | 5.8585 |

两项 checksum 分别保持 12000 和 4000。专项 TestMacroExpansion 5/5、TestSimulation 39/39、TestMacros 9/9 通过。该修正只消除重复全表重建，不改变运行期求值路径。

增量索引修改后，Release `all-test-targets all-profile-targets` 构建及 CTest 18/18 通过；Debug 同样构建成功。首次 Debug CTest 因未设置动态 Qt 运行路径全部以 `0xc0000135` 启动失败，加入 `D:/qt/qt5-debug-64/bin` 并使用 offscreen 后 18/18 通过；没有修改测试或生产代码处理该环境问题。

## 9. 最终结论

- 正式设计已同步到 `call-resolution.md`、`formula-analysis.md`、`simulation.md`、`simulation-ui.md`、`stateful-functions.md`、`array-access-and-computation.md`、`object-lifetime.md` 等当前文档，NEWS 已补充用户可见变化。
- 主 profile 记录见 `docs/profile/static-macro-expansion.md`。状态宏相对等价直接 INTEG 的三轮均值成本为标量 Euler +18.4%、数组 Euler +33.8%、标量 RK4 +19.6%、数组 RK4 +33.9%，主要来自实际展开变量及历史记录。没有发现新的重复全表重建类异常，不继续扩大性能修改。
- 数组测试专用展开求值辅助的分配不视为生产热点；生产数组状态以 IntegratedState 对照为准。内部展开变量是否保留用户可见历史如需调整，必须另立设计，不在本次收尾中删除。
- 文档审查同时修正了“随机、延迟、历史状态未实现”的过时表述：这些功能已分别实现，Queue/Conveyor 仍是未实现的独立分类。
- Release 和 Debug 全量构建与 CTest 均已通过。最终工作为文档、临时产物清理和合并收尾，不再增加生产功能。

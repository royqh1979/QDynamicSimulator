# 多公式宏结构重构计划

创建时间：2026-11-30 07:06:07 +0800

分支：`refactor/multi-equation-macros`，基于 `master` 的 `3885be7`。

## 1. 重构证据与问题

Vensim 资料 `docs/references/vensim/mdl-format.md:244-264` 明确说明：宏名和每个输出各有一条方程，宏内还可以定义内部变量，形成自包含的局部方程环境。因此宏不是单个表达式，也不是“主公式 + 输出公式”的封闭类型。

当前实现只支持主公式和输出公式：

- `MacroDefinitionData` 分列 `equation`、带公式的 `outputs`，没有内部定义集合；
- `CompiledMacroDefinition` 再分列主 `formula` 和输出 `formulas`；
- Evaluator 先执行主公式，再遍历输出公式，输出引用不能统一作为普通局部槽读取；
- MDL 导入器在 `MdlFile.cpp` 对内部变量直接报错；
- Analysis 只分析主公式和默认参数，输出公式及完整的局部依赖没有统一进入同一模型；
- `Document::defineMacro()` 写入 `m_macros` 时把 key 的 outputCount 固定为 1，而 `MacroDefinition::signature()` 使用实际输出数，容器 key 与对象身份不一致。

继续添加“内部变量公式列表”而不统一上述结构会形成第三套公式通道。本次做完整垂直迁移，不保留旧平行表示。

## 2. 目标模型

### 2.1 唯一权威表示

宏由调用接口和局部定义集合组成：

```text
MacroDefinition
├─ displayName / nameKey
├─ inputs：有序名称 + 可选默认表达式
├─ outputs：有序名称，不另存公式
└─ equations：有序局部定义集合
   ├─ 宏名 = 主返回表达式
   ├─ 输出名 = 输出表达式
   └─ 内部局部名 = 中间表达式
```

DTO 对应调整为：

- `MacroParameterData` 保持名称和可选默认表达式；
- `MacroOutputData` 只声明名称；
- 新增统一的 `MacroEquationData { displayName, equation }`；
- `MacroDefinitionData` 使用一个 `equations` 集合，删除独立 `equation` 和输出内嵌公式。

主返回、输出和内部变量的唯一区别是接口角色，不是公式存储位置。所有定义都具有 displayName/nameKey 和不可变 Formula。Document 拥有源定义，Plan 拥有绑定 AST；不引入第三套可编辑或可变模型。

### 2.2 名称和签名不变量

- 宏名、输入、输出和内部变量在同一个宏作用域内检查 nameKey 唯一性；输入不能有局部定义，宏名和每个输出必须恰好有一条定义。
- 内部变量可以遮蔽当前允许的全局回退名称；现有未加 `$` 的全局引用行为本次不改变。Vensim 的显式 `modelVariable$` 规则属于独立待办。
- MacroSignature 仍是 nameKey + 形参总数 + 含主返回的输出总数。`m_macros` 的 key 必须直接取同一个签名，不得再固定输出数。
- 重载冲突同时考虑输出数；`setMacro()` 使用同一签名定位，不建立第二套组合 key。

### 2.3 编译与执行

采用已验证的 ValueArena/ExecutionStack 分工：

```text
ValueArena
├─ 全局阶段 Value 区域
├─ 宏内部变量的实际 Value 区域
└─ valueSP

ExecutionStack::StackEntry = Value 或 ValueSlot
├─ Value：直接标量输入或 ArrayValue 句柄
├─ ValueSlot：内部变量或实际输出目标
├─ entrySP
└─ Frame 数组 + frameCount、caller base / entry base
```

- 输入实参仍各求值一次并直接作为 Value 条目；默认参数仍按既有前参规则执行。内部变量在 Arena 构造实际 Value，再将 ValueSlot 压入 Stack。输出只压入实际目标 slot，不分配或复制 Value。
- 宏方程是声明式定义，不依赖文本先后。编译器根据局部引用建立 DAG，以稳定拓扑序执行；局部代数环明确诊断为 `macro-algebraic-cycle`。
- 每条局部方程在每次宏调用中最多执行一次；内部变量读取对应 StackEntry，输出公式直接写实际目标。主返回不是局部变量，不占条目；内部依赖先完成，再求值主公式，最后执行输出。无输出时直接返回 EvaluationResult，有输出时只暂存主结果到输出完成。共享中间变量不会重复求值。
- 通用求值和 Simulation Plan 使用同一个局部依赖/拓扑构建器。Plan 在编译期保存绑定公式、slot 和稳定执行顺序；通用无 Plan 求值只建立短寿命执行描述，不把派生顺序写回 Document。
- LocalReferenceNode 统一按 caller entry base+slot 读取输入/内部变量；MacroOutput 引用按当前调用点的输出位置直接解析实际 ValueSlot。目标支持 ModelVariable、caller MacroLocal 和 caller MacroOutput，嵌套转发不复制。
- 普通主返回仍走 EvaluationResult。删除 OutputReferenceStack，输出值只存在实际目标所属的全局或 caller 局部位置。
- 输入条目的只读由编译器限制，不作为输出目标；内部变量和输出可写。StackEntry 不保存长期指针，ValueSlot 在阶段切换时结合 base 计算。
- 输出目标描述属于每个 MacroCallNode，不属于共享 MacroDefinition。Plan 编译期已知是否含内部变量，据此决定 Arena 局部容量；无内部变量时不分配固定局部区。
- 无输出/有输出模板实例继续共享实现；多公式支持不得重新扩大无输出简单宏的独立调用路径。

### 2.4 删除旧结构

完成后删除：

- MacroDefinitionData::equation 和 MacroOutputData::equation；
- MacroDefinition 的独立主 Formula 与 MacroOutput 内嵌 Formula；
- CompiledMacroDefinition 的独立主/输出 Formula 容器；
- Evaluator 的 `outputRoot()` 及主/输出分两次编译、求值的平行通道；
- 整个 OutputReferenceStack；ReferenceTargetKind::MacroOutput 和 OutputTargetKind::MacroOutput 保留为直接 slot 别名语义；
- MDL “Macro internal variables are not supported” 拒绝分支。

旧接口直接迁移到统一接口，不保留同时可写的兼容入口。

## 3. I/O 与语义边界

### MDL

- 按宏记录顺序收集所有 `target = expression`，统一进入 equations；声明头只提供输入/输出接口。
- 主方程、输出方程和内部方程使用包含全部局部名称的同一符号表做空格名称规范化，修复当前只规范化主公式、遗漏输出公式的问题。
- 重复、缺失定义和非法局部名称明确失败；不再因内部变量本身拒绝宏。

### QDS

- `<parm>` 和 `<output>` 只保存接口声明；统一使用带 `target` 的 `<eqn>` 保存全部局部定义。
- 读写共用同一 MacroDefinitionData，不保存 slot、拓扑序或展开调用。
- 更新现有测试夹具，不保留新旧两套宏 XML 解析路径。

### XMILE 与本轮非目标

- 当前 XMILE 不能无损表达输出参数时继续明确拒绝；含内部局部定义的宏同样不得静默导出为主公式。
- 不支持 Stock/Delay 等带状态宏、宏内数组形参声明、单位替换和 `$` 全局变量语法；这些不是多公式重构的隐含承诺。
- 不修改模型变量、Document 撤销/重做或画布结构；宏目前无独立图形编辑器。

## 4. 实施顺序

1. 迁移 MacroDefinitionData/Definition 和签名索引，统一全部局部定义及校验。
2. 迁移 Analysis、绑定 AST、CompiledMacroDefinition 和 Evaluator，共用局部 DAG、slot 与执行协议。
3. 迁移 MDL/QDS/XMILE 边界及所有调用点、测试夹具，删除旧结构。
4. 补齐正常、错误、嵌套、数组、递归和持久化验证，扩展宏 profile。
5. 自我审核旧字段和特殊分支，执行 Release 后 Debug 全量回归并停止等待审核。

## 5. 验收场景

- 主返回、多个输出和多个内部变量；公式文本顺序与依赖顺序不同。
- 中间变量被主返回和多个输出共享，但每次调用只求值一次。
- 局部名称遮蔽、默认参数、嵌套输出经局部槽转发、合法直接/间接递归和深度限制。
- 标量/数组、Euler/RK4、条件短路、失败前缀和 Plan 移动。
- 重复局部定义、输入被重复定义、缺失主/输出方程、未知局部引用和局部代数环。
- 现有无输出宏、add3 输出宏和 DELAYP 结果不变；输出生产依赖和重复写入诊断保持。
- MDL/QDS 往返保持全部公式及接口；XMILE 对不能表达的宏明确拒绝。
- `profile-output-parameters` 增加多内部公式和共享中间变量场景，记录编译/运行、checksum、分配及与简单宏的对比；检查是否重复构建拓扑、重复遍历公式或分配逐公式容器。
- Release 后 Debug 构建 `all-test-targets all-profile-targets`，CTest 全部通过；`git diff --check` 无错误，无临时产物。

## 6. 评审点

实施前需确认：统一 equations + 局部 slot、声明式拓扑执行、通用求值的短寿命派生描述，以及不保留旧宏模型/解析通道。任何证据要求改变这些边界时，先更新本计划并重新评审。

## 7. 实施与验证记录

已按统一 MacroEquation 完成模型、签名索引、Analysis、绑定 AST、MDL/QDS/XMILE 和执行器迁移。内部变量实际 Value 位于 ValueArena，ExecutionStack 条目为直接 Value 或 ValueSlot；输出直接写最终目标，OutputReferenceStack 已删除。Plan 记录局部拓扑和局部容量，主返回不占局部条目。

新增测试覆盖乱序多方程、共享中间值、局部遮蔽、局部环、重复定义/输入写入、通用求值、嵌套输出、数组内部值和输出、MDL 含空格局部名称、QDS 往返及 XMILE 拒绝。调试中修正了测试自身的重复写入、主返回数组元素误判、整个数组结果写回，以及主公式与输出的执行顺序；最终顺序为内部依赖、主公式、输出。

Profile 首轮发现简单宏约 11% 回退，原因是主返回多余写入/复制及无条件局部遍历。最终按编译结构生成单公式、多个无输出定义、多个带输出定义的模板实例，无输出单公式恢复基线。最终三轮无输出宏均值 260.397→260.939 ns/步（约 +0.2%）；带输出宏最终三轮均值 299.416→312.217 ns/步（约 +4.3%），DELAYP 约 -4.5%，内部变量场景及原始轮次见 [性能验证](../profile/multi-equation-macros.md)。

Release 与 Debug 均构建 `all-test-targets all-profile-targets`，CTest 各 17/17 通过。Debug 首次执行因未将动态 Qt 的 `D:/qt/qt5-debug-64/bin` 加入 PATH，全部进程以 `0xc0000135` 启动失败；按本机环境修正 PATH、使用 offscreen 和字体目录后全部通过，该启动问题不计为产品测试失败。

## 8. 带输出回退的证据审查

此前直接比较包含不同场景数量的 gprof 总 self-time，是无效归因，已在正式 profile 文档撤回。为 `profile-output-parameters` 增加第三参数场景过滤后，两边仅运行同一 `macro_with_output`，五轮普通 Release 均值为 292.708→309.553 ns/步（约 +5.8%），checksum 33 不变，候选分配次数反而较少。

同负载 `-pg` 中，候选 invokeMacroImpl self-time 为 0.07 s，基线为 0.09 s；候选 evaluate 也更低，Runner/执行 lambda 只有小幅采样差异。没有证据支持此前“通用 assignStackValue 导致 invoke 变慢”的说法。Lookup 定义、内联状态和分配量也都不能解释该回退。当时尚未找到可归因的单一热点，因此继续增加分阶段计时，而不是停止审查。

## 9. 同负载分阶段 Cycle 证据

在专用 `QDS_PROFILE_MACRO_TIMING` 构建中，以 `__rdtsc()` 分别累计 invoke、参数、setup、主公式、输出公式和写回；普通 Release 不包含这些计时。三轮同一 macro_with_output 的平均 cycles/调用：

| 阶段 | 基线 | 候选 | 差异 |
| --- | ---: | ---: | ---: |
| 参数求值 | 66.067 | 50.066 | -16.001 |
| 帧/条目建立 | 16.790 | 22.970 | +6.180 |
| 主公式及结果处理 | 48.381 | 59.961 | +11.580 |
| 输出公式 | 29.975 | 31.194 | +1.219 |
| 输出写回 | 20.867 | 28.884 | +8.017 |
| 整个 invoke（含计时和其它工作） | 329.687 | 353.106 | +23.419 |

这证明差异分布在主结果暂存、输出写回和条目建立等阶段，参数求值反而改善；不是单一 Lookup、分配或内联问题。阶段归属仍只用于定位实际开销，不夸大为某一条机器指令的精确成本。计时工具、开关和三轮原始值随 profile 保留。

含可选计时支架的普通 Release 与 Debug 均构建全部测试/profile 目标，CTest 各 17/17 通过。候选保留在重构分支供审核，不自动提交或合并。

# 宏参数与局部引用角色重构计划

创建时间：2026-11-30 18:41:26 +0800

建议分支：`refactor/macro-reference-roles`，基于 `c428306`。本文只记录目标和迁移方案，实施前不修改生产代码。

## 1. 现状证据

当前同一个语义区别分散在多处：

- `LocalReferenceNode` 对参数、内部变量和输出一律使用 `ReferenceTargetKind::MacroLocal`，只另存 slot。
- `ExecutionStack::value()` 通过 variant 在每次通用读取时恢复“直接 Value 或 ValueSlot”类型。
- SimulationCompiler 的 `m_locals` 同时保存参数、主返回、内部变量和输出，并另用 `m_writableLocals` 排除参数和主返回。
- 通用无 Plan 求值的 `localIndex()` 再按 parameters/equations 推导一次角色。
- 主返回不是可寻址的局部值，却也进入 `m_locals`，其 slot 与首个非主返回条目可能重合。

这些表达重复描述“参数是直接、只读值；内部变量和输出是通过 slot 寻址的可写局部值”。继续增加局部特判只会扩大维护成本。

## 2. 目标模型

### 2.1 引用角色

`ReferenceTargetKind` 增加 `MacroParameter`，与 `MacroLocal` 分别表示：

| 角色 | 来源 | 存储 | 可写性 | 求值访问 |
| --- | --- | --- | --- | --- |
| MacroParameter | 实参或默认表达式 | ExecutionStack 直接 Value | 只读 | `directValue(frame.base + slot)` |
| MacroLocal | 非主返回的内部变量或输出 | 全局或宏局部 ValueArena，通过 ValueSlot 定位 | 可写 | `slotValue(frame.base + slot)` |

不增加 `FormulaNodeKind`，不增加 MacroMain 节点。`LocalReferenceNode` 继续使用同一个类，只在创建时传入正确 ReferenceTargetKind；Kind 已存在于基类，不增加节点字段。

主返回仍由 CompiledFormula 求值并经 EvaluationResult 返回，不占局部 slot。递归继续由 MacroCallNode 表达。

### 2.2 编译期唯一角色来源

SimulationCompiler 将当前混合的 `m_locals` 拆成职责明确的映射：

- 参数映射：nameKey → 直接参数 slot；
- 局部映射：nameKey → 非主返回局部 slot，条目天然可写；
- 当前主返回名称单独保存，供主返回诊断和非法输出目标检查。

`LocalReferenceNode` 创建时直接使用对应 Kind。输出目标位于局部映射即可写；位于参数映射或等于主返回名称时明确报告 `invalid-output-target`，不得落入全局变量解析后静默改变语义。

删除 `m_writableLocals`。不得同时保留“Kind 判断”和“独立 writable 集合”两套规则。

### 2.3 求值访问

ExecutionStack 提供明确的 `directValue()` 和 `slotValue()` 访问器，variant 只负责条目析构，不再用于热路径类型分派：

- `localReference()` 按节点 Kind 选择访问器；
- 普通内置函数实参明确使用 `directValue()`；
- 输出和内部变量写回明确使用 `slotValue()`；
- 通用无 Plan 求值的名称解析返回 `{slot, ReferenceTargetKind}`，在查名时一次确定角色，不重复比较 slot；
- 删除通用 `ExecutionStack::value()`，不恢复 `isSlot()`，不引入 raw pointer。

slot 布局保持不变。Debug 下在 LocalReference 和访问器中断言：索引位于当前 Frame 自有范围，MacroParameter 对应参数区，MacroLocal 对应非主返回局部区。越界是编译/实现错误，不能按另一种类型继续读取。

## 3. 主返回与兼容边界

主返回定义需要 CompiledFormula，但主返回引用不需要节点。普通宏名调用和递归的解析不得改变。

当前 `m_locals` 包含主返回，拆分时必须先用测试固定以下行为：

- 宏名带参数调用及直接/间接递归；
- 主返回作为非法输出目标时的 `invalid-output-target`；
- 宏名作为普通 Reference 时的现有解析结果。若该路径暴露“主返回被当作实际局部值”的既有 bug，先单独报告并确认修复边界，不在重构中静默改变合法模型结果。

## 4. 删除项与非目标

完成后删除：

- `m_writableLocals` 及所有写入、清理和查询；
- `LocalReferenceNode` 构造函数中硬编码的唯一 MacroLocal；
- `ExecutionStack::value()` 及 variant 热路径类型判断；
- 通用无 Plan 求值中重复推导存储角色的接口。

明确不做：

- 不改 raw pointer、ValueArena、StackEntry variant 的析构模型；
- 不改 MacroEquation、CompiledMacroDefinition、输出位置反向映射和局部 DAG；
- 不改主返回存储、输出写回、Euler/RK4、Delay 或其它内置函数；
- 不增加 MacroMain 节点或新的 FormulaNodeKind；
- 不顺带调整画布、I/O、名称规范化和持久化格式。

## 5. 实施顺序

1. **测试保护**：补充/确认默认参数、前参、内部变量、输出、主返回递归、非法输出目标、嵌套输出、数组、Euler/RK4 和通用无 Plan 求值的现有行为。
2. **绑定角色垂直迁移**：增加 MacroParameter，LocalReferenceNode 接收 Kind；SimulationCompiler 拆分参数/局部映射并单独处理主返回名称。
3. **求值访问迁移**：引入 directValue/slotValue，迁移 LocalReference、普通内置实参、输出写回和通用无 Plan 求值，删除通用 value()。
4. **删除平行可写性模型**：删除 m_writableLocals，输出目标直接按参数/局部/主返回角色诊断。
5. **审核与文档**：搜索旧接口和重复推导，更新 call-resolution、formula-analysis、NEWS 和本计划，保留性能对照。
6. **验收后停止**：不自动提交、合并、推送或开始下一项重构。

中间阶段不保留两种可写性规则或两种 LocalReference 读取协议；如需分提交，各提交只承载完整、可测试的一层，不形成长期兼容层。

## 6. 测试与性能验收

### 功能测试

- 实参、默认参数及前参引用为 MacroParameter，直接 Value 的标量和数组读取正确。
- 内部变量和输出为 MacroLocal，局部 DAG、共享中间值和写回正确。
- 参数和主返回不能作为输出目标；重复输出及嵌套输出诊断不变。
- 主返回递归、直接/间接嵌套、局部遮蔽和通用无 Plan 求值保持。
- 数组逐元素输出、条件短路、错误前缀、Euler/RK4 和 Frame 深度限制保持。
- Debug 断言覆盖合法 Frame 布局；不得通过越界后换类型读取掩盖编译错误。

### 性能与回归

- 以 `c428306` 为对照，复用 `profile-output-parameters`：无输出、单输出、1～5 输出、内部变量、DELAYP、Euler/RK4 及非 invoke。
- 同时运行通用宏求值相关 profile，检查是否消除运行时 variant 判断和 Frame 元数据重复读取；不预设性能收益。
- Release 后 Debug 构建 `all-test-targets all-profile-targets`，CTest 全部通过，`git diff --check` 无错误。
- 若性能回退，先按实际热点审查，不以结构更清晰为名隐瞒；结构保留与性能优化分别决策。

## 7. 完成标准

- MacroParameter/MacroLocal 是引用角色的唯一权威表达，slot 只负责定位。
- m_writableLocals、通用 value() 和重复类型推导全部删除，主返回不引入第三套节点语义。
- 全部合法模型结果、诊断、嵌套输出和持久化行为保持；既有 bug 单独记录并经确认处理。
- 文档、测试和 profile 完整，双配置回归通过后停止等待用户审核。

## 8. 实施记录

已在 `refactor/macro-reference-roles` 完成垂直迁移：

- ReferenceTargetKind 增加 MacroParameter；LocalReferenceNode 创建时传入参数或局部角色。
- SimulationCompiler 分离参数映射、非主返回局部映射和主返回名称，m_writableLocals 已删除。
- ExecutionStack 使用 directValue/slotValue，通用 value() 已删除；普通内置实参、输出写回和通用无 Plan 求值均已迁移。
- Debug 断言检查 LocalReference 的 Frame 范围及 Kind 与参数区的一致性，Release 不计算这些断言用元数据。
- 新增 `outputTargetRoles`，覆盖参数和主返回作为非法输出目标。
- 主返回普通 Reference 现在按未定义变量在编译期报告；不再生成指向无实际主返回值 slot 的 LocalReferenceNode。这是对既有不可寻址语义的明确，不引入 MacroMain 节点。

Release 和 Debug 的 TestEvaluation 31 项、TestMacros 9 项、TestSimulation 37 项均通过。

## 9. Profile 与修正

以 `c428306` 为对照，首轮 12 轮均值出现回退：无输出 +3.92%、单输出 +1.42%、非 invoke +2.59%。审查发现 Release 仍计算只用于 Debug 断言的 Frame 参数/方程数量，随后将这些计算移入 `#ifdef QT_DEBUG`，语义不变。

修正后再次 12 轮均值：

| 场景 | `c428306` ns/步 | 角色重构后 ns/步 | 变化 |
| --- | ---: | ---: | ---: |
| 无输出宏 | 258.676 | 269.954 | +4.36% |
| 单输出宏 | 306.454 | 309.407 | +0.96% |
| 非 invoke | 285.794 | 294.898 | +3.19% |

回退仍存在，且不受宏调用影响的非 invoke 也变化，说明不能把全部差异归因于角色判断；但当前数据也不能证明性能收益。保留该结果，不宣称优化。结构验收与性能优化分开决策，不继续追加未经证据支持的调整。

## 10. 最终验收

- Release 全量 CTest 17/17 通过，Debug 全量 CTest 17/17 通过。
- m_writableLocals 和 ExecutionStack::value() 已从生产代码删除；LocalReferenceNode 不再硬编码单一 MacroLocal。
- 设计文档、NEWS 和 [性能记录](../profile/macro-reference-roles.md) 已同步。
- 结构目标已完成；性能回退如实保留，不作为后续自动优化的授权。当前停止等待用户审核，未提交、合并或推送。

## 11. 读取协议复审与复测

全量 directValue/slotValue 分派回退较大，用户确认可保留通用 value() 但必须保留两个 Kind。最终协议为：LocalReference 使用通用 value()；普通内置直接实参使用 directValue()；输出和内部变量写回使用 slotValue()。m_writableLocals 保持删除，分类承担语义和可写性，不再强制所有读取按 Kind 分派。

最新 5 批、每批 8 轮 A/C 对照总体均值：

| 场景 | `c428306` ns/步 | 最终结构 ns/步 | 变化 |
| --- | ---: | ---: | ---: |
| 无输出宏 | 259.614 | 264.932 | +2.05% |
| 单输出宏 | 304.257 | 306.009 | +0.58% |
| 非 invoke | 288.472 | 291.634 | +1.10% |

该数据不等于“删除 m_writableLocals 导致回退”：该集合只在编译输出目标时查询，不在每步热路径。比较包含 Kind、编译映射和读取实现的全部差异，非 invoke 也有批间方向变化，不能单独归因于 Kind。

Debug 元数据条件统一写为 `#ifdef QT_DEBUG`；Release 编译命令已确认包含 `-DQT_NO_DEBUG`，预处理结果也确认其定义为 1。Simulation.cpp 原有 8 处双重否定一并统一，不改变 Debug/Release 语义。

## 12. QT_DEBUG 统一后的补充 Profile

此前 5 批结果产生于 `#ifndef QT_NO_DEBUG` 改成 `#ifdef QT_DEBUG` 之前，不能作为改后数据。已在最终代码上按相同 5×8 方案补测：

| 场景 | `c428306` ns/步 | 最终结构 ns/步 | 变化 |
| --- | ---: | ---: | ---: |
| 无输出宏 | 260.365 | 265.171 | +1.85% |
| 单输出宏 | 310.430 | 309.817 | -0.20% |
| 非 invoke | 287.846 | 291.778 | +1.37% |

无输出五批均为正（+1.42%～+2.07%）；单输出各批为 -1.71%～+0.71%，总体差异处于波动范围；非 invoke 为 +0.76%～+1.69%。最终 Release 和 Debug 全量 CTest 也均 17/17 通过。

# 展开公式 DAG Optimizer 设计与实施计划

创建时间：2026-12-01 17:45:49 +0800

状态：**已完成。Release 与 Debug 全量均为 18/18。最终测试夹具修正待提交；未合并或推送。**

拟用分支：`refactor/expanded-formula-optimizer`；本计划阶段不创建分支或修改生产代码。

## 1. 目标与讨论结论

MacroExpander 当前为每个宏实参、内部方程、主返回和输出建立普通 ExpandedVariable 及 Formula。这保证语义完整，但会产生仅转发引用或仅使用一次的中间赋值公式。

本方案在字面展开之后增加独立 Optimizer，根据展开模型的 AST 和 DAG 消除不必要的生成变量赋值公式：

```text
Document
  → MacroExpander：只做字面展开
  → ExpandedModel Optimizer：复制传播、安全内联及删除随之失效的生成公式
  → StateSlot / 状态布局 / 最终 AST 绑定
  → 初始化与运行期拓扑执行
```

已确认边界：

- Optimizer 是固定的独立编译步骤，默认执行；当前不增加开关、配置接口、逐变量保留或内部历史查看机制。
- MacroExpander 不处理优化，不重新引入参数专用内联。
- 原始 Document 变量及其公式角色、EntityId、数组 assignment 和 Run 历史保留；只删除编译器生成且可证明冗余的变量。
- 优化后的 Plan 不承诺保留 `#...` 内部变量历史。需要完整内部模型时，字面展开结果仍是权威；当前不为此建立第二种运行模式。
- 状态正确性独立于历史可见性。不得通过移动或复制 INTEG、DELAY、INITIAL 等状态调用改变其实例身份。
- 不追求最大内联率；无法证明等价的公式原样保留。

## 2. 为什么放在展开后、布局前

展开时内联会让 MacroExpander 再次承担纯度、引用次数、条件和优化职责；绑定并分配 StateSlot 后再删除变量，又会要求重映射 ValueArena、状态计划、CompiledFormula 节点列表和 Run 下标。

展开后、布局前只需要处理 ExpandedModel、Formula 和 EntityId 依赖，不涉及运行期存储，是最小职责边界。优化完成后再一次性分配最终 StateSlot 和状态布局。

Optimizer 不保存 Document、Formula 或 AST 裸指针；所有转换在同一编译调用内完成。源 Document 和原始 AST 不变，Plan 发布后仍不可变。

## 3. 引用与相位 DAG 边界

Optimizer 使用 ExpandedModel 自己的 nameKey/EntityId 索引，从普通公式、Stock 初值和逐元素公式建立实体引用关系；不建立另一套名称规范化或作用域规则。生成变量身份直接由当前 Document 的原始 EntityId 集合区分，不向 ExpandedVariable 添加 isGenerated、owner、caller 或布局元数据，也不通过 `#` 名称字符串反推角色。

实施审查确认最终 Compiler 的 DAG 还包含 INTEG 初始化/运行期相位、Stock 断环和输出生产者规则，而别名传播只需要实体引用图。两者共用 ExpandedModel 的名称定位，但不强行合并不同语义的 DAG。Optimizer 改变公式后，最终 Compiler 必须从优化后 AST 重新建立相位 DAG，不复用旧边。

不增加新的绑定 NodeType，不在 Optimizer 中复制函数分派、数组广播或状态布局逻辑。

## 4. 优化分类与安全规则

### 4.1 生成别名复制传播

生成变量的完整公式若只是一个模型变量 Reference，则将其全部使用点改为直接引用目标变量：

```text
#x = input
#y = #x + 1

→

#y = input + 1
```

别名链可以反复解析到最终目标。复制的是引用，不是目标公式，因此不会复制随机或状态计算，也不要求目标只使用一次。

规则：

- 只删除生成别名变量；原始变量即使也是引用，也保留其 assignment 和结果历史。
- 不绕过原始数组目标的广播、重排和校验。
- 删除后该生成变量不再成为任何公式的依赖；统一重建索引，不逐项重排 StateSlot，因为此时尚未分配。
- 代数环在展开模型分析中仍是错误，不用别名解析掩盖。

### 4.2 单次使用纯表达式内联

只有同时满足以下条件才允许把生成变量公式代入使用点：

1. 生产者是生成变量，不是原始模型变量；
2. 全部公式 AST 中合计只有一次引用，而不只是 DAG 中只有一个消费者；
3. 使用位置必然求值，不位于 IF 分支、短路逻辑右侧或其它惰性位置；
4. 表达式可证明无随机、状态、历史、外部 Data 及其它副作用；
5. 不移动或复制实际状态调用，不改变 Euler/RK4 阶段、数组元素和宏实例的状态身份；
6. 原始目标的 assignment 边界和 SourceSpan 仍保留。

单次使用允许直接移动 AST 子树，不需要通用 AST 克隆。多消费者、多引用、条件使用或语义不明的公式均保留。

例如：

```text
#x = A + B
#y = #x * 2
result = #y

→

result = (A + B) * 2
```

但以下不得仅凭 DAG 出度内联：

```text
#x = RANDOM(0, 1)
#y = #x * #x          // 一个消费者，但 AST 使用两次

#x = A / B
#y = IF condition THEN #x ELSE 0  // 内联会改变求值时机和错误行为
```

### 4.3 删除范围

本计划只删除经过复制传播或安全内联后已经没有引用的生成变量，不单独实施通用不可达代码删除。这样不会因为删除一条原本独立求值的未使用公式而额外改变数值错误、随机取样或状态推进行为。

共用中间表达式保持原状：

```text
#shared = input * 2
main = #shared + 1
extra = #shared - 1
```

`#shared` 有多个使用点，不内联。当前不实施 Common Subexpression Elimination、常量折叠、常量值传播或跨原始变量内联。

## 5. 对象与执行不变量

- 原始 EntityId、nameKey、displayName、kind、unit、Lookup 和 FlowEndpoints 不变。
- 原始变量仍由统一 Assignment 写入，产生自身 double/ArrayValue 和历史。
- 被保留的状态调用仍属于原静态宏实例和数组元素；多次调用同一宏不会串联状态。
- 实参多次引用仍只求值一次；随机取样次数和顺序、输出生产者单次求值不变。
- 默认参数只引用前序参数的规则不受优化影响。
- 公式错误、SourceSpan 和失败前缀不得因优化被静默忽略；移入原始公式的诊断归属需有明确回归。
- QDS/XMILE/MDL 只保存源 Document，不保存优化 AST 或内部 EntityId。
- Plan 移动、Worker 和历史 Run 的所有权不变；旧 Run 元数据和历史不被后续编译修改。

## 6. 分阶段实施

1. **基线与测试保护**：固定完整展开和优化前的原始变量数值、随机序列、数组、状态、输出和错误行为；记录当前生成变量数、编译和运行 profile。
2. **共享引用分析**：提取展开公式的 EntityId 依赖/使用分析，验证与现有 Compiler 最终依赖一致，不做公式删除。
3. **别名复制传播**：实现生成引用公式转发、失效生成变量删除及索引重建；完成专项和全量回归后测量。
4. **单用纯表达式内联**：仅在别名阶段 profile 表明确有余量时实施；使用 AST 总引用次数、必然求值位置和结构化函数语义作为资格，不增加函数名字符串特判。
5. **最终验证**：分别记录各阶段的编译、运行、分配、变量数和原始输出 checksum；完成 Release 后 Debug 全量回归。
6. **文档与收尾**：实施验证后更新当前设计、NEWS 和 profile；在本计划记录实际修正、异常轮次和最终结果，等待用户审核后再提交、合并或推送。

每个阶段只包含一种可独立归因的优化。没有热点证据时不继续扩大内联范围。

## 7. 测试矩阵

### 结构

- 直接参数、主返回、输出和多级别名链被转发；原始变量和 assignment 保留。
- 单用纯公式可移动；多消费者、同一消费者多次引用及条件/短路位置不移动。
- 默认参数、前序参数、嵌套宏、多内部公式和多个输出正确。
- 优化后索引和最终 DAG 与重新分析结果一致，无悬空引用或旧 EntityId。
- 源 Document、原始 Formula、SourceSpan 和 EntityId 不变。

### 数值与状态

- 标量、数组、异序维度、标量广播、归约和显式元素公式与字面展开一致。
- `Square(RANDOM)` 不重复取样；纯别名转发不改变随机序列。
- VSMOOTH、INTEG、DELAY、INITIAL、PREVIOUS、SAMPLE IF TRUE 的实例和数组元素状态不变。
- 输出参数、DELAYP、Stock/Flow 守恒及 Euler/RK4 各阶段一致。
- 原始 Run 变量结果一致；被删除的内部历史不作为兼容性要求。
- 无效公式、未知引用、重复输出、递归、数值失败、取消和失败前缀行为不被无意改变。

### 持久化与界面

- QDS/XMILE/MDL 往返仍保存源模型，不包含优化结构。
- 同步 Runner、异步 Controller、Worker、Graph/Table、Causes 和 Runs Compare 只依赖原始变量及最终 Plan，不读取已删除内部变量。

## 8. Profile 与验收

复用并按需扩展以下 Release 工具，固定提交、机器、编译器、输入和积分设置：

- `profile-formula`：普通、默认参数和深层嵌套宏的展开/分析/编译耗时；
- `profile-array`：嵌套 Identity 的变量数、分配、运行耗时和原始数组 checksum；
- `profile-integrated-state`：直接 INTEG 与 VSMOOTH 的 Euler/RK4 对比；
- `profile-output-parameters`：共享输出和状态输出的调用次数、分配与结果；
- 普通标量、时间、随机和 Delay 场景作为回退检查。

报告必须同时给出优化前后的总耗时、归一化耗时、公式/变量删除数、分配和原始输出 checksum。编译开销与运行收益分开分析；若收益主要来自少保存内部历史，必须单独列示，不冒充求值加速。

最终要求 Release 后 Debug 的 `all-test-targets` 和 CTest 全量通过。当前独立的 Release `editor-commands/connectToolTargetsFlow` GUI 阻塞不因本工作被隐藏或修改；若仍存在，应明确报告，不能宣称全量通过。

## 9. 非目标与停止规则

- 不做优化开关、逐变量历史保留或额外 UI。
- 不改变 MacroExpander 字面职责，不增加 caller/owner/维度字段。
- 不做通用不可达删除、CSE、常量求值、运行期缓存或新执行器。
- 不内联原始变量，不移动状态调用，不为提升内联率复制有副作用表达式。
- 任何需要平行 DAG、第二套名称解析、StateSlot 重映射补丁或状态专用兼容通道的实现都停止并重新评审。
- 当前只记录设计；后续实施及提交、合并、推送均需明确授权。

## 10. 第一阶段实施记录

- 新增独立 `ExpandedFormulaOptimizer`，只在 `compileSimulation()` 中、StateSlot 和状态布局前执行。它建立实体引用关系，解析生成 Reference 别名链，重写全部使用点并一次重建索引；原始 EntityId 集合来自 Document。
- 内置函数输出目标作为写回位置保留，避免别名删除后丢失 BoundOutputTarget。别名环不解析，实际状态调用不移动。
- 新增嵌套 Identity 结构测试：编译后只保留原始 input/output 两个变量，输出直接引用 input，运行结果为 5。
- 新增原始 Variable、Stock、Flow 和普通原始别名保留测试，同时验证 Stock 初值、Flow 积分和别名历史数值。
- 初次把 Optimizer 接到通用 `expandSimulationModel()` 后，`TestMacros::expandedScopesAndOverloads()` 发现 Twice(Input) 的外部 reader 从一次变成两次。根因是通用 reader 不具备 Run 的 StateSlot 缓存；因此把 Optimizer 移到仿真编译入口，通用展开恢复完整模型和原求值次数。该修复通过后才继续 profile 和全量回归。
- 原 COW 测试通过内部 `#...>input/#...>identity` 历史检查共享。按已确认的优化边界，保留同一输入、Identity 输出、异序维度和修改后分离场景，改为直接比较原始 input/source 与 output/result 的值和共享地址，不再依赖被删除的内部历史。
- 宏展开、宏、仿真、求值和数组专项全部通过。两轮 Release profile 中输出宏运行收益稳定，标量状态宏有收益，数组状态宏基本持平；编译分析和分配增加。完整数据见 `docs/profile/expanded-formula-optimizer.md`。
- Release `all-test-targets` 构建成功，CTest 17/18；唯一失败仍是独立的 `editor-commands/connectToolTargetsFlow`，实际 from=2、预期 source=1。Debug 在正确动态 Qt PATH 和 offscreen 环境下 CTest 18/18。未修改该 GUI 代码，也不把本轮声称为全量通过。
- 单用复杂表达式内联、通用不可达删除、开关和逐变量历史机制均未实施。当前停止，等待用户审核；未提交、合并或推送。

## 11. 第二阶段实施记录

- 第一阶段由用户批准后提交为 `972eb2a Add DAG-based alias elimination for expanded formulas`，随后明确继续第二阶段；该提交未合并或推送。
- 引用分析增加 AST 总引用次数和惰性位置：IF 仅条件保持必然求值，AND/OR 右侧不是必然求值。候选必须全部 AST 合计只引用一次，DAG 出度不足以证明该条件。
- 单用候选还必须通过结构化纯度检查。按 FunctionId 排除随机、时间、测试输入、SELF 和 Lookup，FunctionStateKind 非 None 的状态调用全部保留；不增加名称字符串比较或新 NodeType。
- 候选公式先移入 `std::unordered_map<EntityId, Formula>` 保持 AST 所有权，再递归重写使用点；候选之间成环时整批保留。最终统一删除变量并重建索引，不在 StateSlot 分配后修补布局。
- 新增 `singleUsePureFormulasAreInlined`：Scale(input) 的默认数值参数和主计算均被消除，原始 input/output 保留，输出为 6。该测试在实施前实际为 4 个变量而失败，实施后通过。
- 新增 `conditionalAndSharedArgumentsAreRetained`：Square(1+2) 的纯参数因同一消费者两次引用而保留，结果为 9；Choice(1/0,0) 的参数仍提前求值并保持失败，未因移入 IF 分支而变成成功。既有 Square(RANDOM)、状态宏和多输出回归继续覆盖副作用边界。
- 宏展开专项 12/12，宏、仿真、求值和数组专项全部通过。两轮 profile 中 Scale(TIME) 约减少 25.5%，单输出和局部输出宏约减少 37%，标量状态宏进一步改善；数组状态宏无收益，编译分配增加。详见 `docs/profile/expanded-formula-optimizer.md`。
- 第二阶段 Release `all-test-targets` 构建成功，CTest 17/18；仍仅 `connectToolTargetsFlow` 失败。Debug CTest 18/18。没有修改该 GUI 用例或隐藏失败。
- 当前计划不再增加优化类别。第二阶段经用户批准后提交；未合并或推送。

## 12. inlineSafe 签名迁移

- 用户指出 `inlineFunction()` 的 FunctionId 排除表可以并入 FunctionSignature 静态查询表，并明确批准实施。
- FunctionSignature 在 outputCount 后增加 `inlineSafe=false`，避免现有 DelayP 位置初始化把 outputCount 写入布尔字段。纯数学、数组归约和条件函数显式标记 true；随机、时间、状态、SELF 和 Lookup 保持 false。
- Optimizer 删除整个 FunctionId 排除 switch，Reference 和 Call 直接读取签名 inlineSafe；引用次数、惰性位置和输出写回仍由 AST 上下文决定。
- 新增纯 `Twice(ABS(-3))` 调用内联测试及单用 `Identity(RANDOM)` 参数保留测试。宏展开专项 14/14 通过。
- 两轮同场景 profile 与迁移前持平，分配计数和 checksum 不变；不宣称此次结构迁移带来独立性能收益。
- Release CTest 17/18，仍只有独立的 `connectToolTargetsFlow` 失败；Debug CTest 18/18。签名迁移经用户批准后提交，未合并或推送。

## 13. 全量阻塞根因与完成记录

- 多轮 Release 的 `connectToolTargetsFlow` 在 QDS 打开后比较端点时失败，实际 from=2、预期原 source=1；内存中的创建、undo/redo 和保存前端点断言均已通过。
- 保留并输出实际 document.xml 后确认：connector 保存为 from uid=1、to uid=4，保存结果正确。加载器按非连接元素的记录顺序重新分配内部 EntityId，因此原 ID 不应作为跨加载身份使用。容器次序差异解释了 Release/Debug 表现不同。
- 修正测试夹具：按名称 Variable1/Flow1 找到加载后的变量，遍历唯一 Connector，再比较加载后的端点 ID。生产代码未修改。
- 修正后的原场景通过后，移除临时 XML 输出并再次运行通过；随后 Release 与 Debug 均重新构建 all-test-targets，CTest 各 18/18。
- 这是测试对 EntityId 寿命/重映射的错误假设，不是连接、QDS 保存或加载逻辑 bug。Optimizer 计划至此完成；最终测试修正尚未提交，分支未合并或推送。

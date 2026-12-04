# 字面量输入与 SimulationPlan 复用计划

创建时间：2026-12-04 22:41:08 +0800

## 目标与证据

当前 `SimulationController::start()` 每次都通过 XML 建立 Document 副本并完整编译，`SimulationRunRequest` 独占 move-only Plan。纯数字字面量即使只改变一个数值，也重复展开宏、绑定 AST、分析依赖和建立任务图。与此同时，运行期间继续修改 Document 的要求意味着复用必须由共享不可变 Plan 和每次 Run 独立输入完成，不能原地改写 Plan。

目标模型以 `docs/design/simulation.md` 5.2 和 `docs/design/simulation-ui.md` 第 8 节为准：

- Document 是源公式和当前字面量值的唯一权威；DocumentController 分别维护结果修订和编译修订。
- 编译成功的 Plan 是不可变结构事实，由 `shared_ptr<const SimulationPlan>` 共享持有；每次 Request 固定 Plan、字面量值和结果元数据。
- 普通无维度 Variable 的可选正负号数字字面量是 Run 输入，不生成公式、DAG 或执行任务；Runner 在其它初始化任务之前写入对应 Slot。
- Run 保存当次字面量值，Worker、积分状态、随机流和取消代次仍各自独立。
- MainWindow 的 Lock 只限制 UI 编辑，Slider 通过现有 ChangeSet 写回 Document；Lock 不是缓存键，也不进入持久化。

## 范围与迁移步骤

1. 固定现有 Release 编译和运行 profile，记录完整编译次数、分阶段耗时与结果校验和。
2. 扩展核心 Plan/Runner 输入边界，移除字面量执行任务，保留 Slot、输出和元数据；同步同步调用与异步 Worker。
3. 在 DocumentController 区分编译/结果修订，在 SimulationController 缓存共享 Plan，只对编译修订未变的运行重建 Request 和值表。
4. 实现 MainWindow Lock、Scene 编辑保护和常量 Slider，所有其它写入口保持禁止，活跃 Worker 不被修改。
5. 增加核心数值、元数据、撤销/重做、缓存失效、运行中 Slider、取消/reset/销毁和 UI 交互测试。
6. 使用相同场景复测编译调用次数、编译耗时和 Run 校验和，审查是否仍有重复序列化、解析、绑定或分配。
7. 先 Release 后 Debug 构建全部测试并执行完整 CTest，自审后停止等待审核。

## 非目标与保守边界

- 不新增编译期求值，不把 `INITIAL(X)`、数组、Stock、Data、宏内部变量或特殊模型设置变成 Slider 输入。
- 不修改 Euler/RK4、状态函数、外部数据格式或结果视图，不增加参数扫描和批量实验。
- 不为复用保留一套旧的可变 Plan 或运行期公式覆盖路径。

## 验收边界

- 同一结构修改字面量后，第二次 Run 的完整编译次数不增加，新值用于普通输出、Stock 初值、Euler/RK4 和状态函数输入。
- 非字面量、结构、名称、端点、设置、数组、外部数据输入及 Document reset 仍使缓存失效。
- 每次 Run 的 Slot、名称、单位、输出顺序、字面量值和修订元数据自洽；旧 Run 不变。
- Lock 可手动切换，运行实际开始后自动 Lock，Busy 中禁止 Unlock，结束保持 Lock；其它工具不隐式 Unlock。
- Slider 在 Lock 和运行中只影响后续 Run；普通创建、删除、移动、公式、显示属性、设置、撤销/重做和文档替换均被禁止。
- 取消、失败、reset、替换 Document 和销毁顺序保持现有线程安全；Release/Debug 全量回归及同场景 profile 完成。

## 实施记录

- 通用分类统一为 `isLiteralVariable()`，可包含数组 Literal；Plan 复用和 Slider 使用其子集 `isScalarLiteralVariable()`。特殊模型设置不属于普通变量，两个查询都排除。Run 元数据同步使用 `isLiteral()`，不再把 Literal 与 Constant 作为两种分类。
- 保留默认同步 Runner 的源 Literal 值读取，只解析数字及正负号，不引入一般编译期求值。显式值表覆盖 Stock 初值、INITIAL 和 Euler/RK4 的专项测试已通过。
- QDS XML 副本会重排 EntityId。初次 Worker 集成运行因此报 `invalid-scalar-literal`；修正为在编译修订保证 nameKey 不变时按 nameKey 读取源值，再绑定 Plan 自己的 ID。复用、结构失效、新旧 Run 独立测试通过。
- 新增 UndoStack 状态回调曾在 MainWindow 成员销毁后由 Qt 子对象析构触发，导致堆损坏。未修改 master 的同环境 100 次销毁对照通过；析构入口断开 UndoStack/DocumentController 后，Debug 同场景 100 次通过。
- Lock 初版错误地给 RoutedItem 增加移动标志，造成 Flow 端点重连回归；限定只切换非连接元素后，原重连测试通过。运行中 Slider 测试使用足够长的模型避免完成/取消竞态，连续 5 轮通过。
- 核心基线为 1000 次完整周期 281.141 ms、编译 1000 次、checksum 9000；首轮复用为 10.3388 ms、编译 1 次、checksum 不变。无关场景异常负载及后续稳定轮次记录在 `docs/profile/literal-plan-reuse.md`。
- 编辑器 profile 首次因超过 300 秒尚未输出而延长时限；完整执行后定位到自定义校验 73 是末值算错（`1 + 999 % 9 == 1`，不是 9），修正夹具而不减少 1000 次场景。Slider 拖动宏另发现通知提前结束宏的问题，已修复并增加多次移动仅一个撤销命令的测试。
- 综合校验随后发现 Lock 奇偶断言写反：从 Locked 开始偶数次切换仍应 Locked。逐次日志证明状态正确交替，已修正 profile 和重复切换单元测试，未修改生产行为。
- 两轮完整编辑器 profile 均通过：Slider 更新 758.156/780.700 ms，Lock 切换 81.2194/83.0008 ms，均为每 1000 次总耗时；两轮 compilationRevision 增量均为 0。
- 最终核心两轮完整周期为 44.2946/44.7486 ms，复用为 1.9533/2.0262 ms；同轮减少约 95.6%/95.5%，checksum 均为 9000，编译次数均为 1000→1。
- Release 全量 CTest 31/31 通过。首次 Debug 构建目录沿用静态 Qt 缓存，offscreen 插件缺失导致无效等待；改用全新动态 Debug Qt 构建后，全量 CTest 31/31 通过。该环境修正不涉及生产代码。
- 自审确认无旧 `isConstantLiteralVariable`/`isConstant()` 接口、无临时 `#if 0` 或诊断 qDebug、无遗留 master 对照 worktree。最终设计、NEWS、翻译和 profile 已同步，未提交、合并或推送。

# ChangeNotification 画布变化分类重构计划

创建时间：2026-12-05 20:11:04（本地时间，Asia/Shanghai）

## 1. 背景与问题

`ChangeNotification.updated` 当前混合表示公式、单位、范围、名称、位置、端点、Route、字体等全部对象修改。`DiagramScene` 无法区分这些变化，只能刷新全部对应 Item、障碍索引、依赖路径和 Slider 代理。Scalar Literal 拖动因此反复进入无关的 Scene 同步和 Slider 位置回写；仅在 Widget 中增加跳过条件不能消除职责不清和无效画布工作。

已确认的直接路径为：`setScalarLiteralValue()` → `setEquation()` → `pushChanges()` → `documentChanged(updated)` → `DiagramScene::applyChangeNotification()`。真实鼠标拖动的手柄回归必须保留为正式测试，不能用 `QSlider::setValue()` 代替。

## 2. 目标模型

- `ChangeRecord.before/after` 是变化分类的唯一事实来源；Controller 不为不同接收方另建编辑通道或快照。
- `ChangeNotification.updated` 保留完整语义：已有对象的任意模型或显示属性变化都列入其中。
- 新增 `ChangeNotification.diagramUpdated`，它是 `updated` 的子集，只表示现有画布投影需要刷新。
- `added`、`removed` 和 `documentReset` 语义不变；创建、删除和 reset 仍由 Scene 全量处理。
- 画布变化字段统一限定为：`kind`、`displayName`、`content`、`flowEndpoints`、`from/to`、`position`、`route`、`font`。其中名称和正文虽属于 Document，仍是当前 Item 的可见内容。
- 公式、初值、维度、数组元素公式、单位、说明、Lookup、SimulationRange、Data 插值和原始序列不进入 `diagramUpdated`；后续若画布增加这些数据的可见投影，必须先扩展权威分类和测试。
- `DiagramScene` 只消费 `added/removed/diagramUpdated/documentReset`。没有这些变化时不刷新 Item、障碍、路径、控制句柄或 Slider 代理。
- `ScalarLiteralSlider` 消费 `updated/removed/documentReset`，自行刷新数值和范围；Scene 只在选择、Lock、移动和 reset 时管理代理的显示及位置。鼠标按住期间不回写手柄位置，释放后仍接受外部模型值。
- 其它接收方本轮不改变刷新策略，不把局部分类扩大成 Model Panel 或结果区的另一项重构。

## 3. 范围与迁移步骤

1. 在 `ChangeSet.h` 增加 `diagramUpdated`，在当前设计中固定字段分类和子集不变量。
2. 在 `DocumentController` 的普通编辑和 undo/redo 汇聚路径中共用一个分类函数，保证直接编辑、撤销和重做得到一致通知。
3. 将 Scene 的 updated 循环切换到 `diagramUpdated`，对纯模型更新提前返回；移除模型更新时的 Slider 代理重同步。
4. 将 Slider 刷新限制在当前变量的相关通知，保留拖动中的 Widget 状态边界。
5. 增加通知分类、undo/redo、真实鼠标拖动和画布不刷新测试；保留名称、正文、位置、端点、Route、字体等原有同步场景。
6. 运行受影响测试、可重复 profile、Release 后 Debug 全量回归，再检查差异和过时文档。

## 4. 非目标

- 不引入第二套 Document、ChangeSet、通知信号或持久化格式。
- 不改变 EntityId、命令、QUndoStack、QDS/XMILE/MDL、SimulationPlan 或 Run 语义。
- 不处理 Model Panel、Constants Table 等其它视图的细粒度刷新。
- 不顺带实现增量公式分析、诊断图标或新的画布投影。
- 不用兼容层保留“所有 updated 都刷新 Scene”的旧路径。

## 5. 验收边界

- 纯公式和 SimulationRange 修改只进入 `updated`，`diagramUpdated` 为空，Scene 不发出由 Item 刷新导致的变化。
- 名称、Comment 正文、位置、Flow/Connector 端点、Route、字体及其 undo/redo 均同时进入 `updated` 和 `diagramUpdated`，画面保持同步。
- 创建、删除、级联删除、复制粘贴和 reset 行为不变。
- `r:/wfinv1.mdl` 的 productivity 场景以真实鼠标拖动验证：手柄实际移动，数值按 Range/Step 更新，一次拖动只产生一个 undo 宏，compilationRevision 不变。
- 无 Slider 的纯公式编辑不触发 Scene 重绘；Slider 自身必要的数值显示更新不属于无关 Item 刷新。
- 同场景 profile 审查重复刷新是否消失；既有函数和仿真计算路径不受影响。
- Release、Debug 全量测试均通过后停止并等待审核，不自动提交、合并或推送。

## 6. 实施记录

- 术语评审后将候选字段从 `canvasUpdated` 统一改为 `diagramUpdated`：QDS 使用 `<diagram>`，Core 使用 `Document::diagram()` 和 `DiagramDefinition`；`ViewElement` 与 `DiagramView` 保留各自既有含义。
- Controller 的普通编辑通过 `appendChangeNotification()` 汇聚，undo/redo 的已有对象更新通过同一 `appendUpdatedNotification()` 分类；创建和删除仍按应用后的实际存在性处理，避免把 undo 删除误判为再次删除。
- Scene 对纯模型更新提前返回；Slider 仅处理当前 ID 的 updated/removed/reset。几何自审进一步将 Variable 的尺寸计算收敛到 `variableBodySize()`，绘制、命中、边界和刷新不维护重复公式。
- `diagramChangeNotifications` 已覆盖纯公式与 Range 不刷新 Scene、公式 undo/redo、名称及名称 undo/redo、位置、字体、Comment 正文、Flow/Connector 端点和 Route 分类。
- `lockAndScalarLiteralSlider` 使用真实鼠标事件检查手柄矩形移动和 undo 宏；`wfinvLiteralSliderDrag` 使用仓库内与用户场景相同的 `tests/data/wfinv.mdl` 完成导入、模拟、选择 productivity 和拖动端到端验证。上述专项测试已通过。
- Profile 增加 `scalar_literal_diagram_updates` 调用次数：1000 次 Literal 数值更新和 1000 次 Range 编辑合计必须为 0，不能只凭墙钟时间判断无关 Scene 工作是否消失。
- 首次 Release 后台构建与几何自审修改并行，读到了成员函数调整中的中间源码状态；该轮不作为验证结果。冻结生产代码后重新执行完整 Release/profile，再执行 Debug 全量回归。

## 7. 默认 SimulationRange 职责修正

用户复测发现无显式 Range 的 productivity 在拖动时 min/max 仍发生变化。新增断言先复现最大值从 2 变为 4，根因是 Slider 每次收到公式更新都按新 Literal 值重新推导默认 Range。

评审明确否决了两种错误归属：不把默认 Range 算法留在 Slider，也不由 Document 自动创建。最终职责为：Document 只保存和校验可选 Range；FormulaEditorDialog 在没有 Range 时提供默认值，只有用户确认对话框后才写回，取消、只读或未打开对话框均不生成。没有已保存 Range 的 Scalar Literal 不显示 Slider。

实现已删除 Slider 的默认 Range 算法及缓存状态，Scene 和 Slider 都以 `ModelElement::simulationRange()` 为显示前提。`wfinvLiteralSliderDrag` 先验证无 Range 不显示，再通过公式编辑器确认生成 `[0,2,0.01]`，随后模拟并拖动手柄，且拖动全程 min/max 保持 `0/2`。公式编辑器测试同时覆盖取消不生成、默认值和确认持久化。

## 8. 最终验收

- Release 全量回归 31/31 通过，Debug 全量回归 31/31 通过。
- 两轮完整 `profile-editor 1000` 均通过综合校验，`scalar_literal_diagram_updates=0`，编译修订增量为 0。第一轮高负载、第二轮较低负载的原始结果均保留，不计算误导性的墙钟收益。
- Debug 验证期间发现 endpointTargetHighlight 新断言把 Item 本地 shape 误作 Scene 坐标，采样到了空白区域；修正为先 mapToScene，并保留截图前显式 repaint。该问题是测试坐标错误，不是生产绘制回退。
- 最终设计固定为 diagramUpdated 子集和公式编辑器负责默认 Range，不保留 Slider 自动 Range、Document 自动 Range 或旧的全 updated Scene 刷新路径。

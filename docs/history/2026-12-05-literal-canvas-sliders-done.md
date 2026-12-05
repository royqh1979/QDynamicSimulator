# Scalar Literal 画布控件与 Simulation Range 迁移计划

创建时间：2026-12-05 18:25:55 +0800

## 目标与现状问题

现有 Constants Dock 把变量选择、当前值、最小值、最大值和步长混在同一个表单中，范围只保存在 Widget 会话，无法进入 QDS/MDL，也没有画布选中项控件。数值框固定 12 位小数，产生大量无意义尾随零。Variable 仍使用椭圆，Flow 名称区域不在实际 `shape()` 命中路径中。

目标模型：

- Document 是 Scalar Literal 当前公式值和可选 `SimulationRange{minimum,maximum,step}` 的唯一权威；范围只接受无维度普通标量 Literal，且三个数值有限、min<=max、step>0。
- 范围是显示/编辑元数据，不进入公式 AST，不改变仿真结果或编译修订；QDS 与 MDL 持久化及 undo/redo、复制粘贴复用现有 ElementData/ChangeSet。
- MDL 仅将三个有限数值的 `[min,max,step]` 识别为 Simulation range；其它范围语法继续保留现有未保留警告。
- Constants Dock 改为名称/当前值表格，编辑值通过 DocumentController；画布选中 Literal 下方显示 Slider，Slider 下方显示 min/current/max。
- FormulaEditorDialog 分为 Formula 和 Simulation range 两页，Lock 时所有页只读。范围仍与公式值分离，不新增编译期求值。
- 画布控件由 DiagramScene 拥有，仅保存 EntityId；删除、reset、解锁和多选时隐藏并失效，不保存 Document raw pointer。
- 所有数值使用去尾随零格式；Variable 图标为 `[V]`、Stock 为矩形内 `S`，Variable 默认无边框矩形，Flow 名称纳入选择命中区。

## 范围与步骤

1. 定义 SimulationRange、ElementData/Document/Controller 修改与 QDS/MDL 往返协议，先补持久化测试。
2. 用 Constants 表格替换 Dock 表单，保留全部 Scalar Literal 排序、选择联动和编辑能力。
3. 将公式编辑器拆成两页并接入范围命令；Lock 只读。
4. 在 Scene 实现选中 Literal 的画布 Slider，统一生命周期和位置同步。
5. 更新 SVG、Variable 形状/边界和 Flow `shape()`。
6. 补齐正常、边界、非法范围、撤销/重做、QDS/MDL、Lock/运行中编辑、删除/reset、选择与数值格式测试。
7. 扩展现有 EditorProfile，测量表格刷新、画布 Slider 更新和范围编辑；检查重复创建、分配与遍历。
8. 先 Release 后 Debug 全量回归，自审后停止等待审核。

## 非目标与不变量

- 不改变仿真执行、Plan 复用、INITIAL、Data、Stock、数组和特殊模型设置语义。
- 不新增编译期求值，不让 Range 参与计算或历史 Run 元数据。
- 不为兼容而保留第二套范围状态；删除 Widget 私有范围存储。
- 不改变默认无保存布局时的结果 Dock 行为，保留此前 Dock 恢复修复。
- 不引入第三方 UI 或数值库。

## 验收边界

- QDS 和 MDL 范围往返、非法范围拒绝、复制粘贴和 undo/redo 一致；不支持的 MDL 范围仍警告。
- Lock/运行中 Slider 和 Constants 表格可编辑后续 Run 的当前值；其它公式字段只读。
- 选中、切换、移动、删除、文档 reset、Lock/Unlock 时画布控件位置与生命周期正确。
- Constants 表格和公式范围不显示无意义尾随零；Variable 形状及 Flow 名称点击命中符合要求。
- 全部测试与适用 profile 通过，无新增临时输出或平行模型。

## 实施记录

- `SimulationRange` 已成为 ElementData 的可选元数据，支持类型/有限值校验、undo/redo、复制粘贴、QDS 和 MDL 三元范围导入；非 Literal 或其它 MDL 范围仍警告，不影响结果或编译修订。
- Constants Dock 已改为名称/当前值表格。公式编辑器拆分 Formula 与 Simulation range，Range 缺省按当前值推导，Lock 时两页只读。数值显示统一去尾随零。
- 画布 Slider 由 Scene 按需创建，Lock 且单选合法 Literal 时显示并同步位置，reset/解锁/多选/删除隐藏。首次实现中 reset 会清除代理，已改为同步时创建；不再给空 Scene 添加隐藏 Item。
- Constants 表格刷新时抑制选择信号，避免恢复当前行覆盖画布选择。非 Literal 保留当前合法项。
- Variable 改为默认无边框矩形并保留选择/端点高亮描边；Flow `shape()` 联合路径与名称矩形，名称点击可选中。Variable/Stock SVG 已更新。
- 覆盖 Range 校验与撤销、QDS/MDL、只读与伸缩、Lock/运行中编辑、reset、形状与名称命中、去尾随零测试。
- Release CTest 31/31、动态 Debug CTest 31/31 通过；完整编辑器 profile 通过。Slider 更新 1547.13 ms/1000 次，Range 编辑 1459.29 ms/1000 次，模型面板选择 877.212 ms/1000 次，Stock 诊断 452.563 ms/1000 次。

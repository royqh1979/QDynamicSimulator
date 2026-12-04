# Model 面板树刷新性能修正计划

创建时间：2026-12-04 12:38:12 +0800

## 目标与证据

Model 面板初版在每次过滤或 Document 通知时清空并重建 QTreeWidget。`profile-editor 1000` 两次停止响应，GDB 栈均位于 `ModelPanel::refresh()` 的 `QTreeWidgetItem::addChild()`、QAbstractItemModel::endInsertRows() 和 Qt 定时器注销路径。仅设置 `setUpdatesEnabled(false)` 没有消除该路径，第二次运行仍停止响应。

目标是在保持固定分类、组内名称排序、过滤和双击激活语义的前提下，消除未变化节点的反复创建、删除和重新插入，不修改 Document 或撤销语义。

## 方案与验收

1. 保存分类和 EntityId→树项索引，树项由 QTreeWidget 继续独占拥有；Document 替换或 Controller 销毁时先使索引失效，再清空树。
2. 刷新时按当前 Document 计算分类和排序；复用未变化节点，仅对新增、删除、移动或名称变化执行必要更新。文本过滤只切换现有节点可见性，不重建树。
3. 保留全部八类、大小写折叠名称排序、EntityId 次序、过滤、双击、undo/redo 和文档重置测试。
4. 重跑 `profile-editor 1000`，要求进程正常结束并记录 `model_panel_refresh`、`model_panel_filter` 和既有创建/连线指标；若仍停止响应则继续依据栈定位，不把取消运行算作通过。
5. 最终执行 Release 后 Debug 全量 CTest，更新设计、profile 和本文件实际结果；不自动提交、合并或推送。

## 实际过程与结果

- 首次过滤修正把文本变化改为只切换可见性，但第二次 profile 的栈仍显示完整树重建；禁用视图更新本身不足，因此两次运行均取消，不作为性能通过依据。
- 最终实现保存分类和 EntityId→树项索引。刷新先删除失效条目，再复用现有节点；只有新增、类别变化或排序位置变化才移动/插入节点。名称和可见性仅在值实际变化时写入。Controller 失效时先清索引再清空树。
- 新增改名重排、删除/undo 恢复和文档替换测试；可见性断言按用户可见分类计数，不依赖隐藏节点的原始 topLevelItemCount。
- 最终 `profile-editor 1000` 正常结束，约 122 秒。1000 元素模型面板刷新 1000 次为 1186.95 ms，过滤 1000 次为 227.978 ms；既有创建预览为 2.8771 ms/1000 次，undo 写入为 0。剪贴板警告与功能校验分离。
- Release 核心、I/O 和其余编辑器场景通过，TestEditor 仅既有剪贴板占用失败，其余 79 项通过；Debug 全量 31/31 通过。

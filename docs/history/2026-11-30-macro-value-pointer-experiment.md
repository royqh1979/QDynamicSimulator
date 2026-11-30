# 宏局部值与输出别名 ValuePointer 实验

创建时间：2026-11-30 17:47:10 +0800

分支：`experiment/macro-value-pointers`，基于 `0fb138b`。

## 1. 目标

验证 ExecutionStack 的间接条目从 ValueSlot 改为当次调用解析的 `Value *` 后，是否减少地址解析开销，同时保持多方程宏、内部局部变量、嵌套输出、数组及 Euler/RK4 语义不变。

比较基线为同分支前一提交 `0fb138b`，使用相同 `profile-output-parameters` 场景和普通 Release，不改变测试数值或删除不利轮次。

## 2. 不变量

- ValueArena 在 Run 初始化时一次分配，运行期间不重新分配；局部 push 只在预留位置构造 Value。
- 输出指针在当次调用、当前状态区域已经确定后解析，仅存在于 ExecutionStack 调用帧，不进入 Document、Plan、AST、历史 Run 或跨阶段容器。
- caller 的局部 Value 在被调宏返回前不会 restore；嵌套输出直接转发最终目标指针。
- 输入仍是直接 Value，不为输入引入指针或第三种 variant alternative。
- ValueArena 仍按 slot 管理自身局部存储和 valueSP；ExecutionStack 的指针不拥有 Value，也不参与其析构。

## 3. 范围

- `StackEntry` 由 `variant<Value, ValueSlot>` 改为 `variant<Value, Value *>`。
- ExecutionStack 提供 push/access pointer 的接口；局部 push 在 Arena 分配后立即解析地址。
- `resolveOutput()` 直接解析最终 `Value *`，不再先返回 ValueSlot 再由写回阶段查 Arena。
- 不改 MacroEquation、CompiledMacroDefinition、输出位置映射、局部 DAG 或状态积分。

## 4. 验证

- 现有 TestEvaluation、TestSimulation、TestMacros 全量覆盖。
- 重点检查嵌套输出、caller 局部值、数组逐元素写回、递归、Euler/RK4、条件短路和错误路径。
- Release 后 Debug 全量 CTest。
- 同机交替比较修改前后无输出、单输出、多输出和非 invoke 场景；若回退或没有可靠收益，记录并撤回，不以设计偏好代替证据。

## 5. 实验结果与撤回建议

### ValuePointer + union 固定布局

间接条目改为 `Value *` 后，又按用户确认将 union 的类型判断改为 Frame 固定布局：参数区直接 Value，输出/内部变量区为指针，LocalReference 在 Debug 下断言 slot 不越界，普通内置参数明确走 directValue，restore 按调用区域析构。

Release 和 Debug 全量 CTest 均 17/17 通过，但 12 轮均值为：

| 场景 | ValueSlot 基线 ns/步 | ValuePointer 固定布局 ns/步 | 变化 |
| --- | ---: | ---: | ---: |
| 无输出宏 | 265.068 | 269.818 | +1.79% |
| 单输出宏 | 312.365 | 311.310 | -0.34% |
| 非 invoke | 292.104 | 293.389 | +0.44% |

没有可靠收益，raw pointer 不保留。

### 保留 ValueSlot，仅移除 isSlot/value

随后撤回 raw pointer，仅将访问器拆为 directValue/slotValue。LocalReference 按 Frame 参数个数选择，输出和内部变量直接取 slot，普通函数实参直接取 Value；variant 仍负责析构。专项 Release/Debug 各 31+36 项通过。

12 轮均值为：

| 场景 | 原实现 ns/步 | 固定布局访问 ns/步 | 变化 |
| --- | ---: | ---: | ---: |
| 无输出宏 | 263.151 | 267.502 | +1.65% |
| 单输出宏 | 309.615 | 311.607 | +0.64% |
| 非 invoke | 290.263 | 292.341 | +0.72% |

该方案同样没有性能收益。当前实验未提交，等待审核后整体撤回；不把负结果包装成优化，也不继续扩展多输出测量。

## 6. 最终最小清理

按使用点审查后，raw pointer、union 和 LocalReference 布局分派均已撤回。`isSlot()` 只有 `assignStackValue()` 一个显式业务调用点；该函数只处理主返回以外的方程，Setup 保证条目必为输出或内部变量 slot，因此判断冗余。最终只删除该条件及未再使用的 `isSlot()` 接口，保留 ValueSlot、variant 和通用 value()。

此最小版本 Release/Debug 全量 CTest 均 17/17 通过，未追加性能宣称。

## 7. 最小清理提交后 Profile

最小清理由 `c428306` 提交。与提交前 `0fb138b` 同机交替 12 轮：

| 场景 | 提交前 ns/步 | 提交后 ns/步 | 变化 |
| --- | ---: | ---: | ---: |
| 无输出宏 | 261.437 | 258.188 | -1.24% |
| 单输出宏 | 307.182 | 304.302 | -0.94% |
| 非 invoke | 287.811 | 285.234 | -0.90% |

三个场景同向变化，非 invoke 也约快 0.90%，因此不能把全部变化归因于删除 isSlot。单输出与直写公式的相对变化仅约 0.04 个百分点，不能据此宣称独立的写回收益；该清理以消除已证明的冗余判断为理由保留。

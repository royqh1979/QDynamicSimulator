# 宏生成变量统一 Value 绑定重构计划

创建时间：2026-12-01 12:29:01 +0800

分支：`refactor/macro-value-bindings`。

状态：已放弃。assignment 传播、ScopedFormula 和 owner 元数据方案均已撤回；ExpandedVariable 不应与普通变量存在这类差异。内联与该职责问题无关。由 `2026-12-01-macro-expansion-redesign-done.md` 重新审计完整展开语义。

## 1. 问题

`e3ff892` 已让宏输入参数不再继承 LHS 的 assignment 目标，但宏主返回和内部变量仍同时获得调用点的 evaluationDimensions 与 assignmentDimensions。当前职责分离因此只覆盖了参数，仍有生成变量被提前赋予目标数组形状。

## 2. 目标模型

### 2.1 已否决的表示

- 不让宏主返回或内部变量继续保存调用方的 assignmentDimensions。
- 不给 ExpandedVariable 保存 caller evaluationDimensions；变量不能记录其它对象的布局。
- 不新增 ScopedFormula 把 caller 布局存入 Formula/AST；Executor 已有 EvaluationContext。
- 上述 ScopedFormula 和 assignment 传播的生产代码试验均已完整撤回，没有保留兼容路径。

### 2.2 候选 owner 关系

MacroExpander 只记录每个生成变量的 `evaluationOwner` EntityId，即该静态调用实例所属的原始调用目标。原始变量的 owner 是自身，嵌套宏继续使用同一原始调用目标。

owner 只回答“这条展开公式属于哪个调用”，不复制任何 dimensions/shape/layout。目标声明维度由 Document 在编译期直接写入 SimulationPlan；ArrayValue 形成后自行携带维度。Compiler 和 Runner 根据 owner 使用 Plan 中该原始变量的布局设置 EvaluationContext。

ExpandedVariable 不保存 evaluationDimensions 或 assignmentDimensions。只有 Document 原始变量对应的 Plan 目标在 assignment 时按自身声明广播/校验。状态 ArrayLayout 同样从 owner 的 Plan 目标派生，不把布局存到生成变量或 Formula/Node。

该方案只保存调用归属，不保存其它对象的布局；是否采用需在编码前确认。

- 所有宏生成的参数、主返回、内部变量和输出生产者都没有 assignmentDimensions；caller 求值位置保存在各自 ScopedFormula，不作为变量布局。
- 它们在 ScopedFormula 的数组求值作用域中整体产生并保存自身 double/ArrayValue，不从 LHS 预先形成数组。
- 原始模型变量只保存自身声明的 assignment 目标；调用方结果及宏输出目标通过普通引用取得生产者 Value，再按自身目标写入。
- caller 数组位置属于 ScopedFormula/EvaluationScope，不属于 ExpandedVariable。原变量公式使用自身声明作用域；宏生成公式使用 caller 作用域。
- 状态实例从 ScopedFormula 和执行计划获得 ArrayLayout，用于逐元素状态寻址；这不是变量的额外线性布局，也不是参数或宏结果的提前广播。
- 不实施内联，不新增 AST 节点、执行器、参数专用类型或兼容开关。

## 3. 不变量

- Total(2) 与 SUM(2) 在数组目标中一致。
- VSMOOTH、INTEG、DELAY、INITIAL/PREVIOUS 的每元素状态和 Euler/RK4 数值不变。
- 多内部公式、默认参数、嵌套调用和多个输出只求值一次；输出目标引用唯一生产者。
- 直接数组 COW、异序维度、Stock/Flow 守恒、随机序列和历史 Run 不变。
- QDS/XMILE/MDL 只持久化源 Document，不保存展开或 assignment 优化信息。

## 4. 验证与 profile

保留现有全部核心/IO/UI 回归，重点覆盖数组状态宏、嵌套输出、裸维度和随机参数。使用 `profile-integrated-state 100 1000 64 smooth_macro` 对比修改前后的总耗时、归一化耗时、分配和 checksum；必要时补 `profile-output-parameters`。

完成 Release 后 Debug 的 all-test-targets 和 CTest。同步 call-resolution、formula-analysis、array-access、NEWS 和 profile 记录。自审后停止，不自行提交、合并或推送。
# NA 求值检查性能回退分析与优化计划

创建时间：2026-12-02 23:37:18 +0800

分支：`feature/na-evaluation-performance`，基线提交为 `b7816a6`。

## 目标与证据

在不改变 NA 语义的前提下，消除阶段 A 新增检查对无 NA 标量/数组求值造成的稳定性能回退。

三轮独立 master/候选对照中，hyperbolic_scalar 约 +7.53%、gamma_ln_scalar 约 +6.01%、array_aggregation 约 +6.99%，部分数组场景也超过 3%；基础 INTEG 四种场景均在 ±2% 内。原始数据保存在 `/r/profile-na/`。

独立 `-O3 -g -pg` 候选构建显示：

- `containsMissingValue` 共调用 138,000,000 次；
- 内置函数参数检查调用 84,000,000 次，二元运算调用 54,000,000 次；
- 该函数自身 self-time 不能解释全部回退，非内联调用和分支/代码布局是重点；
- gprof 的 `_mcount_private` 和 `__fentry__` 是插桩开销，不归入生产热点。

## 范围与不变量

- NA 仍为 `-2^109`，普通 NaN 协议不变。
- 禁止把标量 NA 广播成数组；不为 ArrayValue 增加全局 NA 禁令，不扫描数组元素。
- 等值判断、标量 IF、XIDZ/VECTOR SELECT 的既有 NA 参数和错误路径不变。
- 不删除标量 NA 检查，不在调用点复制检查逻辑，不新增函数特判表或 NodeType。
- 保留全部专项测试和原始 profile 输出，不清理基线 worktree 或插桩构建。

## 第一阶段：广播边界与标量检查

初步“仅内联 containsMissingValue”方案尚未实施。设计复核明确：性能问题首先来自不必要的数组预扫描，正确边界是在 `broadcast()` 中拒绝标量 NA 广播，而不是给 ArrayValue 增加全局 NA 不变量。

本阶段只实施两项关联修改：

1. `broadcast()` 在目标为非标量维度且输入为 NA 标量时明确失败。
2. `containsMissingValue` 只读取 Value 的 double 分支，不再遍历数组。

不增加 ArrayValue 全局约束，不先进行函数拆分、检查迁移或全局调度改造。若修正后标量非内联调用仍造成稳定回退，再基于新证据评审是否 inline。

## 第二阶段：标量辅助函数内联

广播边界修正后的专项测试全部通过，数组和基础 INTEG 恢复稳定，但标量仍持续回退约 6–10%。此结果与 gprof 的高频非内联辅助调用相互印证，因此仅将 `containsMissingValue` 标记为 inline，不改变第一阶段语义。首轮后半段出现无关场景同步异常，原始数据保留，结论使用后续稳定轮次复核。

修改后的 gprof 和 Release 反汇编均不再包含 `containsMissingValue` 调用或独立符号，确认编译器已自动内联。后续性能对照最终统一改用 10000 次迭代和十轮基线/候选交错测量，避免长测量造成环境干扰。

## 第三阶段：归入 elementwise 既有快速路径

设计复核后，删除辅助函数及 unary、binary、builtin 参数收集处的重复检查。二元 `elementwise` 先取得一次 lhs/rhs 标量指针，在任一侧为 double 时完成 NA 判断和标量处理，再通过 `std::get<ArrayValue>` 取得数组引用并复用于维度与标量—数组分支；等值比较通过 allowMissing 放行。一元 `elementwise` 只在已有 double 快速路径判断。数组不预扫描，select 的标量条件与 broadcast 的广播拒绝保持独立职责。

此阶段取代先前手工展开调用点检查的中间方案，不以移动重复代码代替结构调整。

## 第四阶段：类型查询审查

- `broadcast()` 与一元 `elementwise` 只调用一次 `arrayOf`，标量直接 `std::get<double>`，不再先 `get_if<double>` 后 `arrayOf`。
- `ensurePlanShape()` 只取一次数组指针；标量直接返回，数组继续校验。
- 二元维度推导在条件中保存 `arrayOf` 返回值，不为同一操作数重复调用。
- 二元 `elementwise` 后续标量—数组分支不再重复 `isMissingValue`。
- Queue 开放边界、QDS 和 UI 的直接 double 判断保留；不把其它既有快速路径结构纳入本次重写。

最终 Release、Debug 全量 CTest 均为 23/23。数组与基础 INTEG 未见稳定回退；最终 `safe_division_scalar` 仍约 +5–8%，说明标量 NA 比较本身仍有成本。结果和保留事项完整记录在 `docs/profile/na.md`，不宣称全部场景低于 3%。用户已审核并接受该标量成本及 safe/hyper 同场景对照证据。

## 验证

1. 构建并运行 NA、Queue、VECTOR SELECT 专项测试。
2. 确认反汇编/gprof 不再出现高频非内联 `containsMissingValue` 调用。
3. 使用相同 master worktree 和 Release 候选执行三轮 `profile-builtins`、`profile-array`、基础 INTEG 对照；记录中位数、checksum、调用次数和分配。
4. 任一原有场景稳定回退超过 3% 则停止并报告，不继续试错式修改。
5. 性能边界恢复后执行 Release 后 Debug 全量回归，更新设计/profile/history，停止等待审核。

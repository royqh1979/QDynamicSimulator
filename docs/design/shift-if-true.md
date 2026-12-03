# SHIFT IF TRUE 协议与节点设计

## 1. 当前结论

SHIFT IF TRUE 不能实现为普通 BuiltinCallNode 的数组映射，也不属于 CachedValue、Delay、QueueState 或 Conveyor。首参数同时承担“目标变量身份”和“起始下标选择”，函数会写回目标 Level；普通求值得到的 ArrayValue 已丢失可写变量身份，直接修改句柄还会破坏 COW 和历史 Run。

因此已使用独立 `ArrayShiftNode/Plan` 实现，不复用普通 BuiltinCallNode 或其它状态节点。官方依据见 [SHIFT IF TRUE](https://www.vensim.com/documentation/fn_shift_if_true.html)。

## 2. 已确认语义

签名：`SHIFT_IF_TRUE(var, cond, size, accum, inval)`。

- cond 为真时，从 var 指定起点沿最右维移动 size 个元素，首元素写入 inval。
- accum=0：依次后移，缓存并返回末元素移出量。
- accum!=0：末元素累加倒数第二元素，返回 0。
- 输出按目标选择中保留的外层维度形成；最右移动维不保留。例如 `Population[country,gender,IN VITRO]` 对应每个 country/gender 一个移出量。
- size 必须是有限的正整数，且所选区间不得越过目标最右维。官方关于“可能改动其它变量”的警告是内存安全边界，本实现必须诊断，不能模拟越界写。

## 3. 状态与提交时序

采用与 QueueState 一致的完整 DT 离散协议，避免 RK 中间阶段重复移动：

1. 初始化只建立输出缓存零，不移动目标。
2. 普通初始化/Euler/RK 阶段只读取上一完整 DT 缓存的移出量。
3. 完整 DT 的 Stock/INTEG 积分完成后，在本 DT 起始上下文中求值 cond/size/accum/inval。
4. cond 为真时对刚完成积分的目标执行一次移动，并缓存实际移出量；否则缓存零。
5. 缓存与修改后的目标在下一 DT 一起可见，二者描述同一次状态转换，不会出现“返回值来自积分前、实际移出来自积分后”的不一致。

不采用“K1 先改目标、积分后再改一次”或“每个 RK 阶段直接写数组”的方案。若在 K1 修改而到完整 DT 才返回，则必须另存修改前目标和输出，语义与回滚都更复杂。提交逻辑使用匿名命名空间中的普通内部链接函数，模型、计划、上下文和目标状态显式传参，不用大 lambda 捕获整个 `SimulationRunner::run()` 环境。`arrayShiftPlans` 为空时不调用提交函数，普通无 SHIFT 模型不得在每 DT 承担空函数栈帧和 scope 清理。

## 4. ArrayShiftNode/Plan 职责

`ArrayShiftNode` 保存：

- BoundCallNode 共有参数与 SourceSpan；
- 目标 Stock/INTEG 变量 EntityId/StateSlot；
- 目标下标选择 AST；
- 本调用点的输出状态索引。

`ArrayShiftPlan` 保存：

- 调用节点、目标变量及目标布局；
- 输出 owner、输出 dimensions/shape 和状态 base/count；
- 目标是否为 Stock 或 IntegratedState，供提交时同步实际状态存储。

Run 只保存每个调用点/输出元素的移出量缓存，不复制整个目标数组作为历史。

普通辅助变量、常量和 Lookup 不能作为目标。Stock 直接修改新 ValueArena 状态；INTEG 必须同时修改 IntegratedStateValues 与发布到 ValueArena 的值，禁止两套状态失步。目标数组通过非 const `values()` 触发 COW，确保旧阶段和历史 Run 不被反写。

## 5. 下标与副作用边界

- 首参数根节点必须是可写 Stock/INTEG 模型变量，可为完整引用或 Subscript。
- 宏展开把首参数视为可写引用别名：调用方完整 Stock/INTEG 变量名穿过宏参数和嵌套宏传递，不创建赋值副本；其它参数仍按值展开。实际宏参数本身不是完整模型变量引用时明确拒绝。
- 最右维下标指定移动起点；外层下标沿用普通 Subscript 的维度名、DimensionElement、通配、范围和当前元素规则。
- 提交时按输出元素坐标解析目标起点并检查 size，不能通过首参数数组值反推地址。
- 选择解析复用普通 Subscript 的 `selectArray`，只读切片与可写数组移动不维护两套下标规则。
- 同一 DT 多个调用写同一目标具有顺序依赖。当前在编译期诊断重复写目标，待有真实模型需求后再定义显式顺序；不按变量 ID 偷偷决定覆盖顺序。
- cond 为假时不写目标并返回零；所有运行参数必须有限且不得为 NA，size 只在实际移动时要求正整数且不越界。
- 首参数下标中的 NA 不是合法位置，沿用普通 Subscript 的非法选择诊断。实际选中并参与移动的 `[start, start + size)` 目标元素也不得包含 NA；提交前先以 const 数据访问检查该区间，再触发 COW 和写入。未参与移动的其它目标元素不扫描、不修改，即使其中包含 NA 也不影响本次移动。
- cond/size/accum/inval 或目标区间的 NA 均在当前 DT 的目标和输出发布前失败，不把哨兵解释为真、累加开关、写入值或移出量。普通 NaN/Inf 继续走现有非有限参数错误。

## 6. 依赖协议

输出为 StoredState；var/cond/size/accum/inval 都只在 Commit 读取，不形成当前代数依赖。目标对 Stock/INTEG 的状态断环沿用其状态协议，不能因数组写入被当成普通代数输入。

这意味着输出缓存与目标修改都在完整 DT 后发布，初始化环和运行期拓扑不需要新增运行期调度。

## 7. 验证与 Profile 计划

- accum=0/1、size=1/中间起点/完整最右维、cond 假、inval、越界和非整数 size。
- 多维目标、外层固定/动态下标、不同维度顺序、Stock 与 INTEG、宏多实例。
- Euler/RK4 只移动一次，旧 Run/历史数组不被 COW 反写，多 Run 隔离，QDS 往返。
- 重复写目标、非状态目标、非数组目标和非法首参数诊断。
- 使用官方示例推导黄金数组，不伪造 PLE/PySD 对照。
- Release profile 覆盖 Euler/RK4/多维数组，记录编译/运行耗时、实际移动次数、COW/ArrayData 分配和 checksum；检查每 DT 参数只求值一次、无逐 RK 阶段移动或重复目标复制。
- 完成 Release 后 Debug 全量回归和自我审核后停止，未经审核不提交、合并或推送。

## 8. 实现与验证结果

- 专项 Qt Test 8/8 通过，覆盖 Stock/INTEG、accum、起始下标、多维和不同输出维序、嵌套宏可写别名、历史 COW、多 Run 和 QDS。
- 普通 Subscript 共享解析相关回归通过；Release 与 Debug 全量回归均为 23/23。
- `profile-array-shift 100 1000 16` 的普通函数实现复测结果：Euler 73.6372 ms、RK4 199.988 ms、16 组 full reference 719.655 ms、16 组起始下标 869.826 ms；checksum 和分配规模与既有参考一致。普通标量 Euler 三轮中位数由原基线 285.066 ms 变为 284.825 ms，消除了大 lambda 版本的可复现回退。详见 [SHIFT IF TRUE Profile](../profile/array-shift.md) 和 [标量 Euler 差异定位](../history/2026-12-02-scalar-euler-regression-done.md)。
- 当前未提交、合并或推送，等待审核。

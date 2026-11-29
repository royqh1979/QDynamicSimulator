# CachedValue 函数协议与实施计划

创建时间：2026-11-29 10:55:52 +0800

分支：`feature/sample-if-true`。先核对协议再实现；不自动合并或推送，复用标准 Release/Debug 构建目录。

## 协议核对结论

### 可归为 CachedValue 的函数

- `INITIAL/INIT`：初始时刻求值并保持，已有实现可迁移到统一 CachedValueNode。
- `SAMPLE IF TRUE`：条件为真时采样 input 并保存，条件为假时保持；初始值只在尚无采样且条件为假时使用。官方要求它直接位于等号右侧、不能作为其它表达式的一部分；RK 中间阶段可以变化，报告值按完整时间步保存。参考：[SAMPLE IF TRUE](https://www.vensim.com/documentation/fn_sample_if_true.html) 和 SDXorg/PySD 同模型输出。
- `PREVIOUS`：XMILE 定义为上一 DT 的值，首个 DT 使用 initial。它需要每个完整时间步推进一次前值，不能在 RK 中间阶段推进。参考：本地 `docs/references/xmile-1.1.html` 第 3.5.6 节。
- `REINITIAL`：与 INITIAL 相同，除非从已有仿真恢复时才重新计算。当前没有 resumed run 协议，可作为 INITIAL 同协议函数接入，文档明确当前无恢复差异。参考：[REINITIAL](https://www.vensim.com/documentation/fn_reinitial.html)。

这些函数共享“每调用点/数组元素一个值和初始化标志”，但初始化/更新时间协议不同，不能统一为“首次求值后不变”。CachedValueNode 只承载类型和参数，具体 advance 规则按 kind 分开。

### 不属于 CachedValue 的函数

- `SHIFT IF TRUE`：按最右维度移动数组元素、修改输入变量，并返回移出量或 0。它有变量副作用，不是缓存值读取，必须单独设计，不在本轮实现。参考：[SHIFT IF TRUE](https://www.vensim.com/documentation/fn_shift_if_true.html)。
- DELAY/SMOOTH：需要历史槽或级联积分，保留 DelayPlan，不进入 CachedValue。
- INTEG/FORCST/TREND：有独立动态状态推进规则，后续另议。
- RANDOM 系列：继续使用 RandomStreamState，不进入 CachedValue。

完整分类与官方语义链接见 [状态函数分类与节点设计](../design/stateful-functions.md)。SHIFT IF TRUE 独立为 ArrayShift；ACTIVE INITIAL 独立为 ActiveInitial；TIME SHIFT/CUMULATE 独立为 DataSeries；INTEG/FORCST/TREND 独立为 IntegratedState；QUEUE/CONVEYOR 独立为 QueueState。

## 目标结构

- 新增 CachedValueNode（一类节点，而非每函数一类），kind 为 Initial/SampleIfTrue/Previous/Reinitial。
- CachedValuePlan/CachedValueState 只保存 value、initialized 和数组布局。
- InitialNode 迁移到 CachedValueNode，不保留平行 Initial/DelayKind 类型。
- DelayPlan/DelayState 保持历史与积分职责，不承载 CachedValue。
- 不新增 BoundCallKind，不修改普通内置函数 Binding。

## 实施顺序与验收

1. 迁移 INITIAL/INIT，保持条件短路预初始化、数组、随机初值和全部现有测试。
2. 实现 SAMPLE IF TRUE，强制整个右端公式；覆盖条件取样/保持、初始化真假、数组独立元素、Euler/RK4、非法嵌套和带状态宏。
3. 实现 PREVIOUS，按完整时间步推进前值，覆盖首 DT、后续 DT、Euler/RK4 中间阶段、表达式和数组。
4. REINITIAL 以相同 CachedValue 协议接入，记录当前无 resumed run 差异。
5. SAMPLE 提供 SDXorg/PySD 同模型一致性验证；PREVIOUS/REINITIAL 在 PySD 未实现时以 XMILE/Vensim 协议黄金结果代替，不伪造外部输出。全部函数提供单元测试和 profile；持续更新/保持路径记录表达式读取次数，消除冗余求值、分配和拷贝。
6. 复测安全除法、Delay 和普通仿真，Release 后 Debug 全量验证；按当前授权提交，不合并、不推送。

## 实施记录

- BoundCallNode 已成为公共抽象基类，Builtin/Macro/Lookup/Delay/CachedValue 分别使用派生节点，BoundCallKind、InitialNode 和 DelayKind::Initial 均已删除。
- SAMPLE 的 PySD 标量、数组参考均通过。PREVIOUS/REINITIAL 的 PySD 与 Fixed DELAY 替代参考均因 `NotImplementedError` 放弃，临时替代模型和生成脚本未入库；协议黄金文件明确记录来源。
- PREVIOUS 验收首先发现编译器误把绑定后的 BoundReferenceNode 当原始 ReferenceNode 检查，修正为检查绑定结果的 Variable 类型，并拒绝表达式和 TIME。
- `input=TIME` 的 RK4 回归发现最后一个阶段后 Context 仍指向临时 stage，直接推进会访问失效工作区。Runner 抽取统一 selectState，PREVIOUS 推进前恢复本 DT 已完成值表、DelayState、time 和 DT；Euler/RK4、条件和数组测试均通过。
- 初版协议黄金文件误把 REINITIAL 写成下一 DT 取当前输入，按“无 resumed run 时等同 INITIAL”修正为始终保持初始值，核心断言原本即为该正确语义。
- profile 发现 SAMPLE 单值返回仍创建 QVector。仅为完整数组保留结果容器后，16 元素保持/更新路径分别下降 44.2%/33.1%，checksum 和读取次数不变。最终数据见 [内置函数验证与 Profile](../profile/builtin-functions.md)。

## 最终验收

- Release：构建 `all-test-targets all-profile-targets`，18/18 CTest 通过；`QDS_ENABLE_XMILE_CORPUS_TESTS` 已开启。
- Debug：构建 `all-test-targets`，18/18 CTest 通过。
- 两种配置均使用 `ctest --output-on-failure --repeat until-pass:3`，全部测试首轮通过。
- Release profile：`profile-builtins 1000000 16`、`profile-builtins 1000000 4`、`profile-simulation 1000` 均完成，checksum 正确；热点、读取计数和分配优化结果已写入 `docs/profile/builtin-functions.md`。
- 当前权威设计已同步到 `docs/design/stateful-functions.md`、`simulation.md` 和 `call-resolution.md`。

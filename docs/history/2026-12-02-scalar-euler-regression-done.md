# 普通标量 Euler 耗时差异定位计划

创建时间：2026-12-02 17:35:25 +0800

分支：`analysis/scalar-euler-regression`。

## 目标与边界

定位 ArrayShift 合并后普通标量 Stock/Flow Euler 约 7% 耗时差异的实际来源。只增加可重复的测量工具和文档，不修改生产实现，不自动优化或清理现场。

基线为 `a3f50c2c3dcee8f853c34d07f7496a3913b15a4e`，候选为合并提交 `ee565b0` 所包含的实现。既有对照为基线 287.335 ms、候选 306.939 ms，1000 次 Run、每次 1000 步。

## 方法

1. 在基线和候选的相同 `SimulationProfile.cpp` 测量入口加入 `QDS_PROFILE_SIMULATION_TIMING` 输出，不改算法。
2. 分别建立独立插桩 Release 构建，重置并记录标量 Euler 的 run/setup/initialization/evaluation/rates/history/advance RDTSC 计数。
3. 比较各阶段变化及未覆盖部分，重复测量确认稳定性。若差异只在总 `run()`，再使用符号大小和反汇编对照内联与代码布局。
4. 保留原始输出、基线 worktree 和所有构建目录；确认根因前不拆插桩、不清理。

## 验收与停止条件

- 能用阶段计数和必要的二进制证据说明差异主要落在哪个路径，区分实测事实与推测。
- 若证据不足，明确剩余不确定性，不把空 ArrayShift 计划或编译器布局当作既定根因。
- 形成正式 profile 文档并报告后停止，由用户决定是否实施优化。


## 空计划提交修复（用户已批准）

阶段测量显示 Advance 每 100 万步增加约 4476 万 cycles，约占总 run 差异的 82%。反汇编确认新增 `advanceArrayShifts` 是独立函数，空调用时仍保存 8 个通用寄存器、7 个 XMM 寄存器并建立 0x578 字节栈帧，且执行 scope 清理；主循环直接调用该函数。

修复仅在 `arrayShiftPlans` 非空时调用提交函数。它移除普通模型的每 DT 空函数调用，不改变有 SHIFT 时的参数求值、积分后提交、COW、输出缓存或错误顺序。验收为 SHIFT/普通仿真测试、同场景 Stock/Flow 和分阶段 profile，以及 Release 后 Debug 全量回归。


## Advance 细粒度拆分

用户指出单次空函数调用不足以解释全部差异，要求更细 profile。后续不再以总 Advance 或单次 wall-time 直接下结论。

新增仅在 `QDS_PROFILE_SIMULATION_TIMING` 下生效的 `AdvanceTimer`，按单调阶段切换测量：Setup（状态工作区复制）、Integrate（Euler 净速率与状态积分）、Validate（非有限检查）、Publish（Delay 输出和状态选择）、Previous、Queues、ArrayShift、Commit（交换/移动与形状锁定）。基线和候选使用相同插桩及阶段边界，普通构建为空宏。

同时保留修复前、修复后和当前基线重测数据，区分代码差异与机器波动。若某段仍有稳定差异，再针对该段反汇编或做受控消融，不先提出第二轮优化。


## 受控消融：区分空调用与代码布局

细分阶段没有显示修复后某一阶段持续回退，普通 wall-time 仍有波动。为区分 lambda 空调用与新增大函数导致的代码布局影响，增加一个不提交的独立 worktree 消融版本：完全删除 ArrayShift 提交调用，保留其它候选代码；该版本只用于无 SHIFT 模型测量，不作为实现或第二方案保留。

比较原基线、空计划 guard、完全无调用三组普通 Release 结果。若无调用版恢复到基线而 guard 仍慢，才进一步审查代码布局；若 guard 与无调用版相同，则不能把剩余差异归因于 lambda 本体。


消融结果为：原基线 285.066 ms、空计划 guard 312.301 ms、完全无调用 289.260 ms（均为三轮中位数）。无调用版恢复到基线附近，说明不能将剩余差异归因于每 DT 的实际 ArrayShift 工作；独立大 lambda 对 `SimulationRunner::run()` 的代码布局影响成为主要审查对象。

## 普通函数抽取与同场景复测

用户确认不必使用 lambda，并要求普通 `static` 函数。实现将 ArrayShift 提交体移至 `Simulation.cpp` 匿名命名空间的普通内部链接函数，模型、计划、求值上下文和目标状态全部显式传参；`run()` 保留空计划 guard。没有改变 SHIFT 的求值、提交、COW、INTEG 同步或输出语义。

- 符号表不再包含 ArrayShift lambda；普通函数大小为 `0x1d40`，`SimulationRunner::run()` 为 `0x8680`。后者与 guard 版 `0x8650` 接近，因此不单独以符号大小解释性能，以相同 wall-time 场景为准。
- `profile-simulation 1000` 三轮标量 Euler 为 289.474、284.825、283.071 ms，中位数 284.825 ms；相对原基线 285.066 ms 为 -0.08%。此前 guard 版同组对照中位数为 312.301 ms。
- 标量 RK4 为 776.912、770.356、757.894 ms，中位数 770.356 ms；相对原基线 768.771 ms 为 +0.21%。16 元素 Euler 中位数 2291.50 ms，原基线为 2303.25 ms。
- `profile-array-shift 100 1000 16`：Euler 73.6372 ms、RK4 199.988 ms、16 组 full reference 719.655 ms、16 组起始下标 869.826 ms；checksum 和分配规模与既有参考一致，未见真实 SHIFT 场景回退。
- 原始普通函数输出保留在 `/r/profile-array-shift-comparison/ordinary-function-r1.txt` 至 `r3.txt` 和 `ordinary-function-array-shift.txt`。

结论：本场景不需要 lambda；普通函数显式限定状态边界，并消除了本次可复现的普通标量 Euler 回退。保留细粒度插桩和全部对照现场，等待用户审核，不自动提交、合并、推送或清理。


## 最终回归与审核

普通函数版本的专项测试为 ArrayShift 8/8、Simulation 47/47；Release 和 Debug 均完成 `all-test-targets` 构建及 CTest 23/23，`git diff --check` 通过。用户已批准提交、合并和推送，并继续审查其它大型非 callback lambda；本计划到此完成。

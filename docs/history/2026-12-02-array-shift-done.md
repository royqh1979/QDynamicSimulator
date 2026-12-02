# ArrayShift 与共享下标选择重构计划

创建时间：2026-12-02 16:43:42 +0800

分支：`feature/shift-if-true`。功能协议和节点评审见 [SHIFT IF TRUE 设计](../design/shift-if-true.md)，已获用户认可后实施。

## 目标与范围

为 SHIFT IF TRUE 建立独立 ArrayShiftNode/Plan 和完整 DT 写入协议，同时把普通 Subscript 的选择解析提取为共享能力，供只读切片和可写数组移动共同使用。目标变量身份、选择规则、当前积分状态和历史值分别只有一个权威来源。

## 方法

1. 提取普通 Subscript 的选择项解析，保留现有只读结果和错误行为。
2. 新增 ArrayShiftNode/Plan，绑定 Stock/INTEG 目标和输出缓存；重复写目标及非状态目标在编译期拒绝。
3. 完整 DT 后在旧求值上下文读取参数，在新积分状态上解析目标并执行一次移动；ArrayValue 通过 COW 分离，INTEG 同步内部状态。
4. 宏首参数使用可写引用别名并跨嵌套宏传播，避免把调用方 Stock/INTEG 复制成展开临时变量；其它参数保持赋值语义。
5. 补充正常、边界、错误、多维、Euler/RK4、历史和持久化测试及可重复 profile。

## 非目标

- 不改变普通数组布局、广播、普通宏参数赋值语义、其它状态函数或 Run 发布接口；SHIFT IF TRUE 首参数的可写别名是明确例外。
- 不支持同一 DT 重复写同一目标，不模拟官方警告中的越界写。
- 不为性能预先建立另一套静态下标映射；先以共享解析和 profile 证据判断是否需要优化。

## 验收

普通 Subscript 全量回归不回归；SHIFT IF TRUE 的黄金数组、COW、Stock/INTEG、Euler/RK4、宏、多 Run 和 QDS 测试通过；Release 后 Debug 全量通过；profile 无异常重复移动或历史复制；最终自我审核后停止，未经批准不提交、合并或推送。

## 实施记录

- 新增 ArrayShiftNode/Plan、FunctionStateKind::ArrayShift、输出缓存和完整 DT 提交；普通求值不读取或修改目标。
- 将普通 Subscript 选择项提取为 `Evaluator::selectArray`，通过 `resolveArraySelection` 与提交路径共享；普通数组和 ArrayEvaluation 回归通过。
- Stock 直接写新 ValueArena 状态，INTEG 同步 IntegratedStateValues；ArrayValue 非 const `values()` 负责 COW，历史值独立测试通过。
- 输出维序按维度名兼容校验，不按目标物理顺序要求 owner；完整引用和 `population[C,1]` 起始选择均有黄金测试。
- 宏参数增加可写目标别名，跨嵌套宏保留原始 Stock/INTEG 名称；其它参数仍为赋值展开。不同目标的嵌套宏实例测试通过。
- 重复写目标、非状态/非标量数组目标、非法 size 和嵌套公式位置具有诊断；cond 为假时不验证移动范围，也不写目标。
- 专项测试 8/8，Release 与 Debug 全量均为 23/23。
- Profile 记录 full reference 与显式起始下标；后者耗时约增加 20.1%，分配数和 checksum 一致。未自动增加静态选择映射，保留证据供用户决定是否另行优化。详见 [Profile](../profile/array-shift.md)。
- 计划已完成实现、测试与性能对照，随本分支合并；未推送。


## Stock/Flow 与 INTEG 基线对照（2026-12-02 17:19:47 +0800）

用户要求比较基线和当前实现的 integ/flow 耗时。本阶段只测量分析，不修改生产代码，不自动优化。

- 基线：`master` = `a3f50c2c3dcee8f853c34d07f7496a3913b15a4e`。
- 候选：`feature/shift-if-true` = `2803abd5f34bf4643a5c490efacfe1cdd95d4dad`。
- 同一 Qt 5 static Release 环境；基线使用独立 worktree 和构建目录，候选复用标准 Release 构建。
- Stock/Flow：`profile-simulation 200`，关注标量/数组 Euler、标量 RK4、编译和 checksum。
- INTEG：`profile-integrated-state 100 1000 16`，关注 `integral_euler`、`integral_rk4` 的标量/16 元素运行、编译、分配和 checksum。
- 交替执行三轮，保留所有原始输出；报告总耗时、归一化耗时、波动和变化比例，不以单轮最好结果下结论。
- 原始输出和独立基线构建保留在 `R:`，待用户审核结论后再决定是否清理或开展优化。


### 对照结果

- SHIFT IF TRUE 已提交为 `2803abd`，未合并；本对照没有生产代码改动。
- `profile-simulation 200` 因时间输入场景要求 1000 步而以 26 退出，六个空输出文件保留但不计入结果。改用 `profile-simulation 1000` 和 `pipefail` 后完成三轮。
- Stock/Flow 中位数：标量 Euler +6.823%、标量 RK4 +2.641%、16 元素 Euler +0.224%、编译 -0.071%。
- 初次全函数 INTEG profile 的 RK4 出现 4–5 倍双峰波动，未据此宣称收益或回退。另以 `50 1000 16 integral` 补测三轮：标量 Euler +4.278%、16 元素 Euler -2.029%、标量 RK4 +2.837%、16 元素 RK4 +1.490%。
- 所有有效场景 checksum 和分配计数一致。普通标量路径存在约 3–7% 的耗时增加，数组路径没有一致回退；尚未定位到具体代码根因，不把它归因于未执行的 ArrayShift。
- 完整数据、原始轮次和后续建议见 [Stock/Flow 与 INTEG 对照](../profile/array-shift-integ-flow-comparison.md)。原始输出、基线 worktree 和构建目录均保留，等待用户决定是否继续分析或优化。

# IntegratedState 函数实施计划

创建时间：2026-11-29 16:22:34 +0800

分支：`feature/integrated-state`，基于已合并并推送的 `af609bb`。本轮实现 INTEG/INTEGR、FORCST/FORECAST 和 TREND；不自动合并或推送，除非后续另行授权。

## 1. 协议核对

本地核对摘录：`docs/references/vensim/integrated-state.md`（gitignore，本机保留）。

- INTEG(rate,initial)：独立积分状态，必须作为整个右端公式；initial 决定起始状态，rate 在 Euler/RK4 各阶段积分。
- FORCST(input,averageTime,horizon)：内部 AV 从 input 初始化并按 `(input-AV)/averageTime` 积分；输出 `input*(1+ZIDZ(input-AV,averageTime*AV)*horizon)`。
- TREND(input,averageTime,initialTrend)：内部 AV 从 `input/(1+initialTrend*averageTime)` 初始化并以相同速率积分；输出 `ZIDZ(input-AV,averageTime*ABS(AV))`。

FORCST/FORECAST 共享 FunctionId；INTEG/INTEGR 共享 FunctionId。SINTEG、自动步长、带状态宏和 PREVIOUS(SELF) 不在本轮。

## 2. 目标结构

```text
IntegratedStateNode
├─ IntegratedStateKind：Integral / Forecast / Trend
├─ state：Plan 下标
└─ arguments / nameKey / SourceSpan

IntegratedStatePlan
├─ owner：输出变量 EntityId
├─ call：Plan 自持有 AST 内对应节点（非拥有）
├─ count / base / dimensions / shape
└─ 编译后不可变

Run 内 IntegratedStateState
├─ values：INTEG 积分值或 FORCST/TREND 内部 AV
├─ inputs：最近一次完整求值点的 input
└─ averageTimes：最近一次求值点的 averageTime
```

每个调用点和数组元素拥有独立状态。Plan 移动不改变节点地址；Run 不保存 Plan/AST 指针，历史结果只有数值序列。

## 3. 求值与推进不变量

### INTEG

- 初始化只计算 initial，并把 values 与输出变量状态设为同一初值。
- 普通求值只返回当前积分值，不把 rate 当作代数输出覆盖状态。
- rate 在每个 Euler/RK4 阶段计算一次；只有完整 DT 成功后提交。
- INTEG 必须直接位于等号右侧，嵌套或其它表达式中使用以 `invalid-integ-placement` 拒绝。

### FORCST / TREND

- 初始化读取 input 和协议所需参数，计算 AV 初值；FORCST 初始输出为 input，TREND 初始输出按协议公式得到 initialTrend。
- 每个求值点读取 input、averageTime 和 horizon/initialTrend 中实际需要的参数，保存 input/averageTime 供本阶段速率计算，避免同一表达式重复求值。
- 输出是当前 AV 的代数投影；内部速率使用本阶段 input 和 AV，不在 RK 中间阶段提交到下一 DT。
- 分母为零使用 ZIDZ 规则；速率或非有限状态按现有 Run 失败前缀处理，不替换为零。

### 共同积分边界

- Stock 在语义上等价于 `INTEG(流入−流出,初值)`，StockFlows 继续负责端点和净速率；IntegratedStatePlan 负责 INTEG 与 FORCST/TREND 的专有状态。二者必须调用同一个连续状态积分内核，共享 Euler/RK4 权重、阶段提交、短步长和非有限值检查，不维护两套积分循环。
- 不复用 DelayPlan 或把 Flow 改为积分状态；Flow 仍是速率公式。
- Euler 使用 K1；RK4 使用 `(K1+2K2+2K3+K4)/6`。
- INTEG 的输出值与内部 values 同步；FORCST/TREND 的输出变量在每次求值时由当前 AV 重算。
- 保存时点、取消、失败前缀和数组物理布局沿用现有 Runner。

## 4. 依赖与拓扑

这是本轮必须完成的基础语义，不允许把所有 INTEG 参数不加区分地塞进同一依赖图：

- 普通公式引用同时进入初始化/运行期依赖。
- INTEG 的 initial 只进入初始化依赖，rate 只进入运行期依赖。
- FORCST/TREND 初始化依赖包含 input、averageTime 及 TREND initialTrend；运行期依赖包含 input、averageTime 及 FORCST horizon。
- 积分状态在运行期拓扑中与 Stock 一样断开当前状态反馈，不参与代数环误判；初始化仍按初始表达式检查环。
- Causes 使用运行期依赖；INTEG 初值不是运行期原因，FORCST/TREND 只显示实际运行输入。
- 通用 analyzeDocument 继续用于编辑器校验，不改变其通用公式依赖语义；Compiler 使用自己的分阶段依赖。

## 5. 验证

- INTEG 常量速率、线性速率、解析解、Euler 一阶与 RK4 四阶、初始环/运行反馈、非法 placement、数组元素独立性和短步长。
- FORCST/TREND 标量与数组、零分母、参数变化、Euler/RK4、取消和失败前缀。
- 使用 PySD 同模型生成 INTEG 和自定义 FORCST 参考；TREND 使用 SDXorg `trend`、`subscripted_trend` 的 Vensim 输出。若 PySD 未实现某协议则明确记录，不伪造参考。
- FORCST 官方示例包含尚未实现的 DELAY FIXED，因此用不含该延迟的自定义模型验证 FORCST 本身，不借机扩大本轮范围。
- 保留 `tests/reference/generate_*.py`、模型和参考输出。

## 6. Profile 与完成边界

新增独立 Release profile，分别记录 INTEG、FORCST、TREND 的编译、Euler/RK4 运行、数组元素步、状态数、checksum、输入/参数求值次数和分配。重点检查同一阶段重复读取 input/averageTime、状态复制和不必要临时数组；复测普通 Stock、Delay 和 CachedValue，防止公共积分循环回退。

完成前更新 `docs/design/stateful-functions.md`、simulation、formula-analysis、需求待办、NEWS 和 profile 索引，执行 Release 后 Debug 全量测试及 XMILE corpus。发现现有结构不适应语义时先转入结构重构，不以条件分支补丁掩盖。

## 7. 实际结果

- INTEG/INTEGR、FORCST/FORECAST、TREND 均已实现，使用独立 IntegratedStateNode/Plan 和 Run 内状态，不复用 Delay/CachedValue。
- Stock 与 INTEG 共用 integratedValue/weightedRate；StockFlows 仍只负责端点净速率。分阶段依赖、运行期状态断环和 Causes 引用均已覆盖。
- FORCST 初始化修正为 AV=input 时直接输出 input，不读取 horizon。STEP 验证场景输出 `[0,10,90]`，与官方公式一致。
- 自定义 INTEG/FORCST 与 PySD 全序列一致；TREND 标量和 20 元素数组与 Vensim 输出一致。参考读取器支持忽略不完整常量列，标量五位小数使用 5e-6 舍入容差。
- 新增 `profile-integrated-state`，两轮结果和公共路径复测见 `docs/profile/integrated-state.md`；下标复用未宣称无证据收益。
- 测试夹具中的保留名 initial 和 TREND 缺少第三参数曾导致回归失败，分别修正为 initial_value 和合法三参数调用；生产语义未因此改变。
- 最终 Release 18/18、Debug 18/18 CTest 通过，XMILE corpus 开启。PySD 生成的中间 `tests/data/integrated-state.py` 已删除，参考生成脚本和输出保留。
- 当前分支尚未提交、合并或推送，等待审核。

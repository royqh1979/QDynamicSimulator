# 内置函数统一实施计划

状态：2026-12-03 按当前 `Function.cpp`、实际绑定/求值路径和公开函数资料重新审计。本文是当前总计划，不进入 history；每个功能的具体设计仍在对应模块文档中先行评审。LOG(X,Y) 与本计划所列完整 RANDOM 家族已在 `feature/log-random-batch` 实现、提交并完成双配置验证；下一阶段转入 UI。

## 1. 口径与结论

“已实现”必须同时具备签名、编译绑定、实际求值、正常/错误路径测试和可信结果验证；只有 FunctionId、MDL 文本转换或可解析不代表可运行。

审计范围为当前注册表、[官方函数总表](https://www.vensim.com/documentation/22300.html)、公开函数说明及现有设计。官方资料本身也在演进，本文列出当前已识别缺口，不把某张总表当作永远完整的厂商扩展全集。

剩余项目分三类：

1. **协议明确，可以实施**：仍需逐项设计和测试，但不需要猜测算法。
2. **需要新的执行子系统**：算法资料可能完整，当前缺恢复运行、跨 Run 比较、交互、字符串或文件格式等基础设施。
3. **缺关键语义或格式信息**：保持明确拒绝，先取得可复核协议和参考结果，不凭名称实现。

## 2. 已完成的能力基线

- 数学、逻辑和归约：ABS、三角/双曲、EXP/LN/LOG10、POWER/MODULO、INTEGER/INT/QUANTUM、SUM/PROD/MEAN/STDDEV/SIZE/RANK、MAX/MIN/VMAX/VMIN、ELMCOUNT、IF、XIDZ/ZIDZ。
- 时间和基础随机：STEP、PULSE、PULSE TRAIN、RAMP；RANDOM、NORMAL、LOGNORMAL、POISSON、EXPRND，含 Stream ID、固定种子、数组和 Euler/RK4。
- Lookup/数组/矩阵/分配：普通及 AREA/BACKWARD/FORWARD/EXTRAPOLATE/INVERT/SLOPE，VECTOR ELM MAP/LOOKUP/SELECT/SORT ORDER/RANK/REORDER，INVERT MATRIX，ALLOCATE BY PRIORITY/AVAILABLE、ALLOC P、MARKETP、DEMAND/SUPPLY AT PRICE。
- 状态和求解器：INTEG/INTEGR、FORCST/FORECAST、TREND、NPV/NPVE、DEPRECIATE 两类、INTERNAL RATE OF RETURN、INITIAL/REINITIAL 当前行为、PREVIOUS、SAMPLE IF TRUE、ACTIVE INITIAL、SHIFT IF TRUE、DELAY/SMOOTH 主系列、DELAYP、DELAY CONVEYOR/BATCH、QUEUE FIFO 和 AGE 查询、SIMULTANEOUS、FIND ZERO。
- Data：NA、原始/派生 DataSeries、TIME SHIFT、CUMULATE/CUMULATEF、X IF MISSING、标量 GET DATA 查询、数组 AT TIME/BETWEEN TIMES、DIRECT CSV/TAB/TXT 多维 Data、DAT 导入 API。

## 3. 协议明确、可以排期实施

| 功能 | 当前缺口与可复用基础 | 实施前必须固定 |
| --- | --- | --- |
| LOG(X,Y) | 当前 LOG 只有单参数自然对数；公开文档明确为任意底对数 | 底数/真数定义域、数组、错误和与 LN/POWER 的一致性 |
| PREVIOUS(SELF,initial) | SELF 当前统一拒绝；CachedValue 已有 | 当前变量自反馈断环、首 DT 和条件未触达语义 |
| SIZE(SELF) | 同上，但只需读取当前目标布局 | 与普通 SIZE、显式元素方程及广播的边界 |
| NET PRESENT VALUE | 五参数财期 NPV 未实现；公开说明详细，可复用财期状态和 RK 冻结经验 | 财期归并、fstart/foffset 初始化、解析黄金结果和短末步 |
| QUEUE FIFO ATTRIB | 九参数属性队列未实现；可扩展 QueueState，不复用纯 AGE 查询冒充 | 属性随 DT 变化、两个初始 Lookup、守恒和整步提交 |
| QUEUE ATTRIB AVERAGE/IN RANGE/MAX/MIN/QUANTITY | 五个属性查询未实现 | 与同一 Run 属性队列绑定、空队列、NA 边界和数组映射 |
| RANDOM 0 1、BETA、BINOMIAL、EXPONENTIAL、GAMMA、NEGATIVE BINOMIAL、NORMAL、POISSON、TRIANGULAR、UNIFORM、WEIBULL | 完整 RANDOM 家族未实现；现有 RandomStreamState 可复用，标准分布算法可用 | stretch→shift→truncate 顺序（仅适用于具有这些参数的签名）、2000 次拒绝后 NA、数组/RK 取样顺序和统计测试 |
| RANDOM LOOKUP | 任意 Lookup PDF 抽样未实现 | 归一化/CDF/反演算法、离散 Lookup、无效 PDF、重复点及 profile |
| GET DIRECT CONSTANTS（文本） | 数字常量外部加载未实现；已有 StringLiteral、文本 Reader 和相对路径协议 | 标量/向量/二维布局、末维向右/次末维向下、cell 末尾 `*` 转置、编译期所有权 |
| GET DIRECT LOOKUPS（文本） | 外部 Lookup 加载未实现，可共享文本 Reader 和 LookupDefinition 校验 | 先用官方示例固定 X/Y 行列映射，不能照抄 DIRECT LOOKUPS 页面中与 DATA 相同的文字而猜测 |
| TABBED ARRAY | 常量数组输入语法未实现 | 解析器位置、行主序、维度长度、QDS/MDL 往返 |
| EXCELDATESERIAL 系列 | 日期序列构造和 YEAR/MONTH_OF_YEAR/DAY/DAY_OF_MONTH/DAY_OF_YEAR/WEEK_OF_YEAR 未实现；QtCore 日期能力足够 | Excel 历元/1900 闰年兼容、参数取整、无效日期和公开模型黄金值 |
| GET TIME VALUE | 公开 measure/relativeTo 规则明确；当前没有 Time Bounds 日期标签和时钟输入协议 | 360 天年/真实历法、系统时钟的非确定性、NOISE SEED 初始化和可重复测试时钟 |
| MESSAGE | 公开返回及 display 规则明确；当前没有 Run 消息输出通道，字符串只允许外部 Data 参数 | 消息归属 Run、RK 中间阶段不发送、display 1–4 及越界值的 UI/日志路由和字符串字面量绑定 |
| WITH LOOKUP 通用执行 | MDL 导入已转换为内联 Lookup，但注册表仍 `simulationSupported=false` | 是否只需要保留导入适配；若支持通用 AST，需专项语法和 LookupDefinition 所有权设计 |

这些项目不是“无需设计”，而是没有已知的信息性阻塞。每一项仍独立实现、测试、profile 和审核。

## 4. 需要执行子系统或协议决策，不是单纯补函数

| 功能 | 当前真正缺少的能力 | 可行性与解锁条件 |
| --- | --- | --- |
| 数组 FIRST/LAST/TOTAL/MIN/MAX/MEAN/MEDIAN/STDV | 当前继续拒绝；AT/BETWEEN 已支持数组 | 技术上可按元素实现，但公开页面没有明确点数/时间/统计是否逐元素；先取得参考输出或由用户评审项目语义，不能直接把首元素当结果 |
| REINITIAL 的 resumed 差异 | 当前没有恢复运行，因此与 INITIAL 相同 | 先设计恢复运行快照、Worker/Run 身份和重初始化时点，再实现差异 |
| VECTOR SELECT 逐元素惰性与细粒度因果 | 当前会执行整个第二参数，数值主协议已支持 | 需要执行器按选择元素求值及依赖细化；按真实模型需求单独立项 |
| RC DECAY/GROW/RAMP/STEP | 测试输入函数可复用时间协议 | 可独立实现解析结果；先固定 Reality Check 语义，不与普通 STEP/RAMP 混淆 |
| RC COMPARE 与全部 RC CHECK | 需要命名跨 Run 输入、grace period、检查报告和失败通道 | 建立 Reality Check 执行/结果子系统后实施，不能塞进普通 BuiltinCall |
| GAME | 需要 Gaming 会话中的用户输入 | 数值引擎外功能；先设计交互会话、普通 Run 回退和 UI 生命周期 |
| String Variable、`?Tag`、GET DIRECT SUBSCRIPT | 当前 StringLiteral 只服务外部参数，没有通用字符串值/变量系统 | 分别评审编译期字符串配置、间接文件映射和下标元素结果；不因 DIRECT DATA 已完成而默认获得 |
| GET XLS DATA/CONSTANTS/LOOKUPS 及 DIRECT 的 XLS/XLSX | 文本协议可复用，但没有 Excel Reader | 先选择许可证兼容、维护可靠的库并评审依赖；不得启动外部 Excel 或把 XLSX 当文本 |
| Lookup/Queue/Conveyor 容器下标和通用归约 | 当前这些状态不是统一的一等 Value 容器 | 需要公开容器访问语义和类型设计；不能用 ArrayValue 首元素或复制整个状态代替 |
| NOISE RNG | 当前明确拒绝引擎选择 | 若只支持当前 mt19937 可继续拒绝；若要求旧版位级复现，需取得对应引擎算法和参考流 |

## 5. 缺关键资料，暂缓实现

| 功能 | 当前阻塞点 | 解锁证据 |
| --- | --- | --- |
| DELAY INFORMATION | 可变延迟下保持/丢弃信息的离散采样、初始化和 RK 顺序没有无歧义参考 | 可复核方程、完整输入/输出序列或官方算法说明 |
| DELAY MATERIAL | 可变延迟管道合并、missval 和提交顺序不足，不能由 DELAY N 推断 | 同上 |
| DELAY PROFILE | 响应 profile 的时间网格、初始分布和 Euler/RK4 细节不足 | 官方示例全序列或明确算法 |
| DERIVN | 公开页只定义 N 阶导数，未给差分格式、历史深度、初始化和 RK 规则 | 差分公式及多阶/变 DT 参考结果 |
| SINTEG 完整组合 | min/max/quant/spec/thresh 各自有说明，但量化舍入、限制/吸附组合顺序及 RK 细节不足 | 组合参数参考序列和明确优先级；不能只做 INTEG 加几个 if 冒充 |
| ALLOCATE AVAILABLE `ptype+10` | 整数变体优先级映射未确认 | 官方算法或覆盖全部变体的参考结果 |
| VDF/VDFX 及 GET VDF 系列 | 非公开二进制格式 | 可实施的公开格式规范和合法测试文件；否则继续 `unsupported-vdf-data` |
| GET 123 DATA/CONSTANTS | 旧 Lotus 123 格式 Reader、样例和实际需求均缺 | 用户明确需求、格式规范和测试文件；低优先级，不影响 DIRECT 文本能力 |

`A FUNCTION OF` 是 Sketch 关系占位，不作为独立数值函数排期。对任何暂缓项，都不能用空壳注册表或返回 0/NA 的假实现消除清单。

## 6. 当前实施范围与顺序

用户已明确：近期只完成 LOG 和完整 RANDOM 家族，随后开始做 UI；其它函数暂不着急。LOG 与 RANDOM 已按以下分组完成并提交；下一阶段是 UI。第 3–5 节保留为完整后备清单，不代表已批准连续实施。

### 阶段 A：LOG

实现 LOG(X,Y) 任意底对数，保留当前 LN 和 LOG10 行为，完成定义域、标量/数组、宏、Euler/RK4、参考结果和 profile 门禁。

### 阶段 B：完整 RANDOM 家族

沿用现有 RandomStreamState 和当前五种基础随机函数，不改变已有调用语义。按协议相近程度逐项审核：

1. RANDOM UNIFORM、RANDOM 0 1、EXPONENTIAL、GAMMA、WEIBULL。
2. RANDOM NORMAL 的完整公共参数形式。
3. BINOMIAL、NEGATIVE BINOMIAL、POISSON。
4. BETA。
5. TRIANGULAR。
6. RANDOM LOOKUP 独立设计 PDF 归一化、CDF 和反演。

每项验证 stretch/shift/truncate（适用时）、2000 次拒绝后的 NA、Stream ID、固定种子、数组和 Euler/RK4 调用顺序、统计分布、错误路径和性能；不得为了清单完成度改变当前 RANDOM/NORMAL/POISSON 等既有签名。

### 阶段 C：转入 UI

LOG 与 RANDOM 完成并审核后，下一产品阶段转向 UI；具体 UI 范围另按现有 SFD、模拟器界面和结果视图设计评审，不把剩余函数顺带带入 UI 工作。

### 后备与暂缓项

NET PRESENT VALUE、SELF、QUEUE ATTRIB、DIRECT CONSTANTS/LOOKUPS、日期时间、MESSAGE、Reality Check、GAME、Excel、容器归约等只保留 backlog，只有用户重新明确排期才实施。DELAY MATERIAL/INFORMATION/PROFILE、DERIVN、SINTEG、`ptype+10`、VDF/VDFX、GET 123 继续受第 5 节证据约束。

## 7. 每项统一验收门禁

1. 先写参数、状态所有权、初始化、Euler/RK4、NA/错误和持久化协议，再实现。
2. 正常、边界、错误、数组、宏、取消、撤销/重做和持久化按适用范围覆盖；不得只测解析。
3. 状态函数验证条件未触达、RK 中间阶段、完整 DT 提交、多 Run 隔离和历史不可变。
4. 参考结果优先级：解析解/不变量、公开官方输出、固定 SDXorg 数据、独立数值实现；PySD 不支持时明确记录，不伪造对照。
5. 每项提供 Release profile，记录调用次数、状态推进、分配、复制和 checksum；不仅记录墙钟时间。
6. 测试进入对应领域 Suite；敏感性分析使用独立 `test-sensitivity`。完整回归必须先 Release 后 Debug 构建 `all-test-targets` 并运行 CTest。
7. 修改 XMILE 导入时显式开启完整 corpus；完成单项后停止等待审核，不自动连续实施清单。

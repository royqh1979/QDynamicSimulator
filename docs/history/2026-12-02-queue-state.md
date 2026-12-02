# QueueState 与 QUEUE FIFO 实施计划

创建时间：2026-12-02 13:48:08 +0800

分支：`feature/queue-state`。

## 范围

实现 `QUEUE FIFO(inflow,outflow,profile,initial,ageRange)` 及 `QUEUE AGE AVERAGE`、`QUEUE AGE OLDEST`、`QUEUE AGE IN RANGE`，支持标量、数组、Euler/RK4、宏展开、直接/间接反馈和初始化。`:NA:` 仅作为 IN RANGE 的开放边界所必需的字面量支持，不展开为通用 Data/NA 协议。

DELAY CONVEYOR、DELAY BATCH、QUEUE FIFO ATTRIB、QUEUE ATTRIB 查询、DataSeries 和 SINTEG 不在本阶段。SINTEG 因常用度低且协议细节不足暂缓。

## 协议依据

本地保存 Vensim 官方资料：

- `QUEUE FIFO`：队列总值类似 INTEG，但内容在 DT 内不变；初始 profile 自动归一化，年龄范围为 `DT…ageRange+DT`；最老项先出；负 inflow/outflow 反转方向；负队列的年龄回退为 DT。
- `QUEUE AGE AVERAGE`：计算最老 quant 个元素的平均年龄；quant<=0 或大于总量时使用全部元素。
- `QUEUE AGE OLDEST`：返回最老非空分箱年龄。
- `QUEUE AGE IN RANGE`：返回闭区间内的数量，`:NA:` 表示开放边界。
- PySD 与 Vensim PLE 均不支持，不能伪造外部对照。

## 目标结构

新增 QueueStateNode/Plan，不复用 Delay/CachedValue/IntegratedState：

```text
QueueStatePlan
├─ owner / ownerSlot / call / kind
├─ profile LookupDefinition const 指针（仅 Plan 内）
├─ count / dimensions / shape
└─ 每个数组元素独立的 total 与年龄分箱

QueueState（Run 内）
├─ initialized
├─ total
└─ 年龄分箱内容
```

初始化按 profile 面积比例分配 initial；每箱上界为 `(index+1)*DT`。整步提交时先以最老内容满足 outflow，再按年龄移动分箱并加入新 inflow。total 可按协议变负，年龄查询在 total<=0 时回退为 DT。

## 依赖与调度

- inflow/outflow 属于 Commit：完整 DT 后采样并推进一次，不在 RK 中间阶段推进。
- profile/initial/ageRange 属于 Initialization。
- QUEUE FIFO 输出和年龄查询读取同一 Run 状态，不建立第二份队列缓存。
- 查询的 quant/min/max 属于 Caller；queue 参数必须绑定到 QUEUE FIFO 变量，普通变量明确报错。
- 不把 QueueState 标记为 Delay 的 requiresSplitScheduling；Commit 不进入当前代数图。

## 验证

- 单峰/多峰初始 profile 的面积归一化、年龄分箱和最老先出。
- inflow/outflow、负流方向、total 变负回退、空队列和开放年龄边界。
- quant<=0、quant 大于总量、范围包含端点、普通变量误用查询。
- 数组元素独立状态、宏调用实例、多个 Run 隔离、Euler/RK4 中间阶段不重复推进。
- 官方 QUEUE functions.mdl 的协议场景和解析黄金结果；无 PySD 对照时明确记录。

## Profile 与验收

记录编译/运行耗时、分箱数、inflow/outflow 求值次数、查询次数、状态分配和 checksum，检查是否按 DT 重复初始化、重复归一化 profile 或在 RK 中间阶段推进。完成专项测试、Release 后 Debug 全量回归、自我审核后停止；未经批准不提交、合并或推送。

## 实施记录

- 新增 QueueStateNode/Plan、Run 内 total 与年龄分箱、FIFO 初始化 profile 归一化、最老先出和完整 DT 提交；QUEUE FIFO 输出在 RK 中间阶段不重复推进。
- 实现 QUEUE AGE AVERAGE、OLDEST、IN RANGE 及 `:NA:` 开放边界。查询按首参数 EntityId 绑定原 FIFO Plan，普通变量和非法 profile/placement 有专门诊断。
- 覆盖标量、数组、负流方向、total 变负回退、quant 边界、开放范围、宏实例、错误、持久化和 QDS 往返，8/8 通过。
- 首次数组 profile 异常，定位为每个元素重复求值 quant 数组表达式；已提升 quant/min/max 到每次公式求值一次。最终动态 quant 从约 16905 ms 降至 8479 ms，约减少 50%。标量 quant 对照保留，完整数据见 [QueueState Profile](../profile/queue-state.md)。
- 全量回归待执行。未实现 Conveyor/Batch、ATTRIB、SINTEG 或通用 Data/NA；这些仍属后续独立协议。

## 最终验证

- `test-queue-state` 为 8/8，覆盖初始化、年龄推进、负流、数组、NA、宏、错误和持久化。
- Debug 全量 all-test-targets 与 CTest 为 20/20。
- Release 核心、I/O 和其它测试通过；`editor-commands` 的 `pngExportAndClipboard` 因系统剪贴板被其它程序占用而失败（OpenClipboard 被拒绝），与 QueueState 改动无关，未修改业务代码掩盖环境问题。
- 未修改 XMILE 导入，因此未开启 XMILE corpus 选项。当前代码和文档未提交、合并或推送，等待审核。

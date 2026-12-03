# Data 数组插值 NA 检查性能优化计划

创建时间：2026-12-03 22:10:00 +0800

## 整体目标

消除 `ded70d3` 引入的部分 NA 数组支持对无缺失数组插值造成的重复遍历和稳定性能回退，同时保持 DIRECT 多维数组、逐元素 NA 锚点和全部既有 Data 语义。当前 DIRECT 功能只提交、不合并；本性能分支基于 `feature/direct-data-arrays`，在该依赖合并且本专项审核前均不合并、不推送。

## 范围与不变量

- 固定 `profile-data` 的 64 个时间点、16 元素数组和 Interpolate 场景；记录总耗时、ns/iteration、checksum、分配次数和字节。
- 对照功能前 `master`、回归基线 `ded70d3` 和优化候选，使用同一 Qt 5.15.18 静态 Release、MinGW GCC 8.1.0 和本机环境。
- 保持标量、无缺失数组、部分 NA 数组、Raw 精确点、HoldBackward/LookForward、范围外端点、Run 历史和 COW 语义。
- 不改变 DIRECT 文件映射、外部布局诊断、数组 GET DATA 查询拒绝边界、取消或持久化。
- 本阶段只消除已证实的重复工作，不引入游标、跨 Run 缓存、Plan 新字段或平行数组表示。

## 方法与步骤

1. 保留 `ded70d3` 的 Release profile 可执行文件；在独立 worktree 构建功能前 `master` 的同一工具。使用相同迭代数进行基线/候选交错测量，保留全部轮次。
2. 在独立 `-O3 -g -pg` 构建中检查 `sampleData`、`hasMissingElement`、`interpolate` 和逐元素慢路径的调用分布；调用次数与源码路径共同确认是否存在两次完整数组遍历。插桩耗时不用于生产性能结论。
3. 优先让 Interpolate 的单次数组遍历同时完成 NA 检查和数值插值：若所有元素有效，直接返回结果；只有发现 NA 才转入现有逐元素有效锚点路径。HoldBackward/LookForward 不在本阶段扩展优化。
4. 先运行 Data、DataCompiler、外部 Data 专项，再执行同场景 profile；若仍有稳定回退，保留结果并分析，不选择最快单轮宣称完成。
5. 完成后依次执行 Release、Debug `all-test-targets` 和全量 CTest，更新当前 Data 设计/主 profile 和本计划实际过程，自审后停止等待审核。

## 验收边界

- 无缺失数组插值不再先完整扫描两个锚点、再完整扫描插值；每次非精确插值只进行一次结果数组遍历，除非发现 NA 后必须转入慢路径。
- 部分 NA 数组仍逐元素使用自身有效前后样本；无缺失结果 checksum 与两个基线一致。
- 分配次数和字节不高于回归基线，不增加隐藏状态或分配。
- 优化后相对 `ded70d3` 有可重复改善，并与功能前 `master` 的同场景结果比较；若有残余差异，记录稳定轮次和原因，不用环境波动包装收益。
- 全部专项与双配置 31 项 CTest 通过，`git diff --check` 通过。

## 阶段 1 实际结果与方案修正

- 功能前 `master` 三轮 array_interpolate 为 88.265、86.529、85.613 ns/次，中位数 86.529；`ded70d3` 前轮为 99.934、102.927、102.684，中位数 102.684，稳定回退约 18.66%。checksum 均为 645.5992，分配均为 147660 次/5906400 字节。
- gprof 的独立 `-O3 -g -pg` 构建中，`sampleData` 有明确 self-time；`hasMissingElement` 被内联，没有独立符号。调用图与源码共同确认回归版在插值前扫描锚点。
- 单次遍历候选将 NA 检查并入插值循环，三轮为 98.353、99.432、101.004 ns/次，中位数 99.432；同期 `ded70d3` 为 102.520、101.994、103.215。仅恢复约 3%，仍比功能前慢约 14.9%，不验收。
- 修正方案：DataSeries 在不可变序列创建时记录是否包含数组元素 NA。无缺失序列以一次 bool 查询进入原始插值实现；含缺失序列才使用检查版插值和逐元素锚点查找。该元数据不是第二份数值数组，不需要失效维护，也不增加 Run/Plan 状态。
- 使用 `if constexpr` 共用检查/原始插值模板实现，避免为两条路径复制数值公式，同时让无缺失路径完全移除逐元素 NA 分支。继续测量构建期检查成本和运行期结果。

## 最终实现与验收

- 最终实现：`DataSeries::create` 构建不可变 `hasMissingArrayElements`；`sampleData` 对无缺失序列直接调用原始插值模板实例。含缺失序列使用 `if constexpr` 检查实例，必要时沿用逐元素锚点路径。没有新增 Run/Plan 状态、缓存或掩码数组。
- 最终候选五轮 array_interpolate 为 90.693、89.421、91.088、87.621、86.884 ns/次，中位数 89.421；同期功能前五轮为 87.102、86.592、89.670、85.941、86.460，中位数 86.592，残余约 3.27%。反向顺序两轮候选为 87.621、86.884，功能前为 85.941、86.460，差约 0.5–2.0%。
- 相对六轮回归基线中位数 102.602 ns/次，最终降低约 12.8%。全部轮次 checksum 为 645.5992，分配为 147660 次/5906400 字节。
- 中期 derived_compile 曾出现候选与功能前约 25% 的反向差异，反向顺序复测后两者均约 10.3–10.5 秒/100000 次，确认是环境波动，不宣称编译收益或回退。
- `test-simulation dataVariables`、`test-external-data directArraysAndMissingValues`、`test-data-compiler arrays/diagnostics` 均通过；Release 和 Debug `all-test-targets` 后 CTest 各 31/31 通过，`git diff --check` 通过。
- 当前分支 `perf/data-array-interpolate-na-check`，依赖未合并的 `ded70d3`。实现与验证完成，尚未提交、合并或推送，等待用户审核。

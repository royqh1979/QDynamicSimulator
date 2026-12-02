# 简单 Vensim 函数实施计划

创建时间：2026-12-02 19:46:15 +0800

分支：`feature/simple-vensim-functions`。

## 目标与范围

实现 Vensim POWER、MODULO、SUPPLY AT PRICE 及统一测试、参考结果和性能验证。Summary List 全表审计后，其它未实现项均不属于无状态、协议明确且可独立验证的简单函数。协议与目标不变量记录在 `docs/design/simple-vensim-functions.md`。本批次为纯函数，不新增状态或节点类型，不使用 state 批次的自动提交授权。

## 步骤

1. 固定官方说明、SDXorg Vensim 输出和基础 INTEG 三轮 profile。
2. 注册 FunctionId/Signature，新增普通 `vensimPower`、`vensimModulo`，`^` 与 POWER 共用幂实现，% 保持独立。
3. 增加标量、数组、错误、宏、Euler/RK4、QDS 和 SDXorg 参考测试。
4. 扩展 `profile-builtins`，检查参数读取次数和重复计算。
5. 复测三轮基础标量/数组 INTEG；超过 3% 回退立即停止，不提交。
6. 完成 Release 后 Debug 全量回归、文档与自我审核，停止等待用户审核。


## Summary List 审计与范围修正

全表审计后将 SUPPLY AT PRICE 纳入本批次。其它未实现项均涉及状态、外部 Data/NA、交互、求解器或专用协议，不属于简单纯函数。DELAY INFORMATION 明确 Not PLE/PLE Plus，且文档示例存在争议，暂缓；XMILE 专用的 SELF/PREVIOUS/SIZE 按用户要求降低优先级。

SUPPLY 类型 1–4 与 DEMAND profile 互补，类型 5 按 Appendix E 的正向弹性和容量截断计算。批量维度与 DEMAND 共用，未复制第二套广播逻辑。

## MDL 导入边界修复

- 裸维度元素在符号表中映射为 `dimension.element`，匹配时输出限定名；其它公式继续保留原显示名，避免破坏既有 MDL 契约。
- INITIAL TIME/FINAL TIME 分别映射为 STARTTIME/STOPTIME。
- POWER 参考模型、rounding、subscripted_round、全部 MDL 与 QDS 回归均通过。没有修改 XMILE 导入，因此未开启 XMILE corpus 选项。

## 统一验证与性能

- 核心：Evaluation 41/41、ArrayEvaluation 19/19、Simulation 49/49；IO：SimulationResults 46/46、MdlFile 35/35。覆盖标量、数组、宏、Euler/RK4、QDS 和 SDXorg Vensim 输出。
- `profile-builtins 1000000 16`：POWER 1155.0223 ms、MODULO 414.2943 ms、SUPPLY 1200.7681 ms；每次变量读取分别为 1、1、2，checksum 正确。
- 既有 hyperbolic 百万次场景出现 4.7e-9 浮点累计误差，旧绝对容差不适合；已改为与其它 profile 一致的相对容差并保留场景。
- 从 `4ab3899` 独立 worktree 重测基线，候选四个 INTEG 场景变化为 +1.96%、+2.65%、+0.10%、+2.92%，均低于 3% 停止线；数组 RK4 接近阈值，原始数据完整保留。


## 最终回归与停止

- Release `all-test-targets` 与 CTest 23/23 通过，Debug 同样为 23/23；`git diff --check` 通过。
- 用户明确完成范围是资料充分、标准明确的函数，而非 Summary List 全表。DELAY INFORMATION/MATERIAL/PROFILE、DERIVN、SINTEG 等资料不足项及原因已写入 `docs/design/builtin-function-roadmap.md` 第 2.6 节。
- 本批次不属于 state 类型，不使用自动提交授权。当前未提交、合并或推送，停止等待用户审核，不开始下一项函数。

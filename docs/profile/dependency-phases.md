# 依赖阶段与循环处理验证及 Profile

复审说明：本文保留首轮旧实现的测量和当时测试预期，不作为当前正确性边界。后续完整参考序列验证已证明 ACTIVE INITIAL + SMOOTH 示例可以静态调度，A、S 与 PySD 全精度结果误差均为 0；`unsupported-runtime-scheduling` 属于待修正漏判。目标协议见 [状态函数依赖审计与静态执行图设计](../design/stateful-dependencies.md)。

## 验证

测试矩阵覆盖：普通无环、当前期代数环、IF 依赖相同/不同、数字常量条件、动态条件、单分支有环、ACTIVE INITIAL 普通模型、ACTIVE INITIAL+SMOOTH 调度拒绝，以及 ACTIVE INITIAL 非循环 Delay。

`unsupported-conditional-dependencies` 只用于 THEN/ELSE 语法依赖集合不同；数字 0/1 不在依赖编译阶段选分支，未来若实现字面条件消除，应属于独立优化器。`unsupported-runtime-scheduling` 用于 ACTIVE INITIAL 通过 Delay 变量反馈到自身的场景，不拒绝普通非循环 Delay。

首轮全量回归发现旧测试仍期待运行期 `incompatible-array-value` 或普通 Failed；这些场景按新协议改为编译期诊断，保留原依赖结构，没有删除场景或修改生产实现来迎合测试。最终 Release 和 Debug 均为 18/18。

## Profile

复用标准 Release 工具：

```bash
profile-simulation.exe 1000
profile-builtins.exe 100000 16
```

两轮 `simulation_compile` 分别为 5.3738 / 5.7117 µs；Euler 为 194.682 / 207.383 ms，RK4 为 571.604 / 587.715 ms，checksum 与既有基线一致。编译期新增 Delay 依赖表和 IF 集合比较，运行期没有新建依赖图、条件重排或 DT 内重复求值。

`active_initial_runtime` 为 96.968 ns/轮、input_reads=1，无缓存分配或额外历史状态。当前只记录结果，不把不同系统负载下的微小变化归因于依赖检查。

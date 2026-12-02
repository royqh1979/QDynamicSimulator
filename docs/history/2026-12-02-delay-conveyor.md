# DELAY CONVEYOR 实施计划

创建时间：2026-12-02 15:18:52 +0800

分支：`feature/delay-conveyor`。

## 范围与协议

实现 `DELAY CONVEYOR(input, ctime, leak, initprofile, inittot, initctime)`，不实现 DELAY BATCH、ATTRIB 或其它 Conveyor 查询。

官方协议：

- input 经 ctime 延迟输出，初始总量 inittot 按 initprofile 分布，初始输出为 `inittot/initctime`；initctime 可与 ctime 不同。
- leak 是单位时间分数泄漏，作用于全部 Level，包括新加入 input；leak=0 时物料守恒。
- ctime 可变时输出使用当前 ctime；初始分布和初始输出由 initctime 决定。
- 连续 Euler/RK 级联：

```text
L1' = N/T * (input - L1/T - leak*L1)
Li' = N/T * (L(i-1)/T - Li/T - leak*Li)
output = LN/T
```

这与官方 `total leakage = ahead level * leak rate` 的整步预测一致。

## 结构

新增 ConveyorStateNode/Plan，不使用 QUEUE FIFO 的离散年龄协议，也不复用普通 Delay N 的初值方式：

- 初始化按 initprofile 面积归一化 inittot，分箱上界为 `(i+1)*DT`，总量之和为 inittot。
- output/sample 分离：普通输出读取当前 Level，Rate 采样 input/ctime/leak。
- 每个数组元素独立 Level；leak/ctime 同阶段只求值一次并复用缓存。
- 使用现有 Euler/RK4 rates 与阶段工作区，完整 DT 后提交，失败不提交。

## 验证

- 无泄漏时初始输出、总量守恒、输入延迟和可变 ctime。
- 非零泄漏时全 Level 衰减及新 input 同样衰减。
- initctime 与 ctime 不同、profile 归一化、数组独立状态、宏实例、非法参数和持久化。
- Euler/RK4、多个 Run、直接/间接反馈、普通非循环模型和 QDS 往返。
- PySD/PLE 不支持，使用官方公式的解析解和黄金结果，不伪造外部对照。

## Profile 与验收

记录编译/运行耗时、Level 数、input/ctime/leak 求值次数、分配和 checksum；检查重复 profile 归一化、重复输出组装和 RK 阶段重复推进。完成 Release 后 Debug 全量回归与自我审核后停止，未经批准不提交、合并或推送。

## 实施记录

- 新增 ConveyorStateNode/Plan、连续 Level、initprofile 归一化、可变 ctime/initctime、全 Level 泄漏和 output/sample 分离。
- 修正签名为 6 个参数，初始输出按 initctime，运行期输出按末级 Level/ctime。Euler/RK4 使用独立阶段状态，完整 DT 后提交。
- 无泄漏时总量守恒；leak 同时作用于全部 Level，包括新 input。数组元素和宏实例独立，非法 profile、placement、负 leak 和非法时间有诊断。
- 测试 6/6，覆盖守恒、泄漏、可变时间、数组、宏和 QDS 持久化。
- `profile-conveyor` 记录：Euler 75.6088 ms、RK4 263.429 ms、数组 6185.11 ms，checksum 一致。详见 [DELAY CONVEYOR Profile](../profile/conveyor.md)。
- Release 与 Debug 全量回归均为 21/21 通过；`git diff --check` 通过，未发现临时调试插桩残留。
- 当前未提交、合并或推送，等待审核。DELAY BATCH 不在本阶段。

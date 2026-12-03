# NPV / NPVE 离散状态协议

## 1. 范围与依据

实现 `NPV(stream,discount rate,init val,factor)` 与 `NPVE(stream,discount rate,init val,factor)` 的标量、数组、宏和 Euler/RK4 仿真。依据为公开的 [NPV](https://www.vensim.com/documentation/fn_npv.html) 和 [NPVE](https://www.vensim.com/documentation/fn_npve.html) 文档。NPV/NPVE 都是当前输出与历史累计共同决定的调用，不是普通纯函数，也不应交给通用 INTEG 数值积分器。

## 2. 状态和公式

复用现有 `IntegratedStateNode`，增加 `IntegratedStateKind::Npv` 与 `Npve`，不新增节点类型。

每次调用/数组元素保存：

- `IntegratedStateState.values`：NPV ACCUM，初始为 init val。
- `IntegratedStateState.discountFactors`：折现因子 df。NPV 初始为 1；NPVE 初始为 `1/(1+discount rate*DT)`。
- `IntegratedStateState.inputs`：当前 stream 的采样值，提交时复用，避免重复读取。

每次求值直接返回：

```text
(accum + stream * df * DT) * factor
```

完整 DT 提交一次：

```text
accum += stream * df * DT
df /= 1 + discount rate * DT
```

不调用 `integratedRates()`、`integratedValue()` 或通用 RK 积分路径；RK 中间阶段只读取和复制状态，不重复推进。当前输出取决于当前 stream 和 factor，因此没有第三个输出缓存。

## 3. 依赖与边界

- stream、discount rate 随当前调用求值，discount rate 还属于状态提交输入；init val 只在初始化读取；factor 在当前输出时读取。
- 使用 `FunctionOutputDependency::Algebraic`，因为当前输出包含 `stream * df * DT`；stream 和 discount rate 分别为 `Caller`、`Caller+alsoRate`。不启用 Delay 独立采样任务，当前 NPV 输出求值时保存 stream，提交直接复用该采样。
- discount rate 可以变化；每个完整 DT 求值一次。factor 可以是任意有限表达式。
- 非有限 stream/rate/factor 或 `1 + rate*DT == 0` 明确报错，不伪造 NaN 继续运行。
- 递推提交使用实际 DT；最终只读输出沿用现有求值上下文的 TIME STEP，数组元素状态独立，历史 Run 不被后续 Run 修改。

## 4. 验证与 profile

- 用官方方程独立展开 NPV/NPVE 的离散序列，比较所有输出时刻，不使用自行猜测的黄金结果。
- 覆盖常量/时变 stream、正负现金流、变 discount rate、init val、factor、数组、宏、Euler/RK4、短末步、错误和 QDS 往返。
- 检查每 DT stream 只采样一次、discount rate 只提交求值一次，无积分速率分配、无 RK 中间推进。
- `profile-integrated-state` 增加 NPV/NPVE 场景并记录运行耗时、checksum、分配次数和字节。
- 同场景基础标量/数组 INTEG 回退超过 3% 必须停止，不提交。
- 完成 Release 后 Debug 全量回归。

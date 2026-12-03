# INTERNAL RATE OF RETURN 财期现金流设计

状态：已实现，双配置全量回归为 31/31；性能见 [IRR Profile](../profile/irr.md)。实现 `INTERNAL RATE OF RETURN(stream,fisc,init,it)` 的标量、owner 数组、宏和 Euler/RK4 仿真。公开依据为 [INTERNAL RATE OF RETURN](https://www.vensim.com/documentation/fn_internal_rate_of_return.html)。

## 1. 独立历史与输出协议

函数保存按财期归并的现金流，而不是普通累计值或 FIND ZERO 代数环。新增 `IrrNode/Plan` 和 Run 内 `IrrState`；每个调用点及 owner 数组元素独立保存：

- fisc、初始现金流 init 及其时间 it；
- 已完成财期现金流和当前财期现金流；
- 下一边界、当前 stream 采样；
- 当前 TIME STEP 的输出缓存和初始化标记。

fisc/init/it 仅初始化读取；fisc 小于初始 TIME STEP 时使用初始 TIME STEP。stream 属于当前代数依赖，其它参数属于 Initialization。

## 2. 财期现金流与 NPV

以 INITIAL TIME 为财期锚点，财期 k 的投资在期末一次性计入。当前输出求值使用已归并历史、当前财期已累计现金流以及当前 stream 对当前 DT 的投影：

```text
C[k] = fiscalCash[k]                  已完成财期 k+1 期末
C[current] = currentCash + stream*DT  当前财期期末
NPV(r) = init*(1+r)^(-itOffset/fisc)
         + sum(C[k]*(1+r)^(-(k+1)))
```

itOffset 为 `it-INITIAL TIME`。完整 DT 提交按实际步长分段累计 stream；跨边界时把当期 C 推入历史并继续后续财期。RK4 中间阶段不提交，也不覆盖当前点 stream 采样。

## 3. 求根与 NA

结果限定为 `-1<r<=1`。r=0 且 NPV=0 时直接返回 0；否则在 `r=-1+1e-9` 与 `r=1` 求 NPV，若存在符号变化则用 100 次二分求根，容差为 `1e-10`。接近 -1 的端点允许无穷用于符号判断，候选点非有限 NPV 或没有端点括区时返回 NA。

该策略与公开“不检测多解”一致：只寻找端点括出的根，不扫描或声称识别全部多解；没有括区、全零、单符号、过大正/负收益率均返回 missingValue，而不是普通 NaN或运行失败。非法 fisc、非有限初始化参数和非法数组仍为明确错误。

当前输出只在初始化和每个 DT 当前点重新求解；RK4 中间阶段直接返回当前缓存，保证 TIME STEP 内不变。NA 是合法结果并进入 Run 历史。

## 4. 数组、持久化与边界

str、fisc/init/it 可按 owner 布局逐元素读取，标量可广播。各元素财期历史和输出缓存独立。Plan 不持有可写历史，QDS/MDL 只保存公式；历史 Run 不被后续运行修改。

首版不检测多根、不承诺与 Vensim 内部求根迭代一致；公开样例没有现成输出文件，因此使用可解析现金流和独立 NPV 代入验证，不伪造 PySD/Vensim 输出。

## 5. 验证与 Profile

覆盖：

1. 单期 `init=-100,C=120` 得到 0.2，两期 121 得到 0.1，负收益和正负反向现金流。
2. 全零、单符号、无括区和超出 [-1,1] 返回 NA；r=0。
3. 财期归并、非整数 DT、跨多个财期、短末步、init 时间和初始化后参数变化不影响状态。
4. owner 数组、宏、Euler/RK4、多 Run 隔离、QDS/MDL 往返和非根部诊断。
5. RK 中间阶段只求一次根，完整 DT 只提交一次；NA 可参与既有等值和 IF 协议。

独立 `profile-irr` 记录标量/数组、Euler/RK4 的编译与 Run 耗时、求根次数、NPV 求值、财期滚动、历史长度、分配和 checksum，并与 NPV 对照。完成后执行 Release 后 Debug 全量回归和自我审核，再停止等待评审。

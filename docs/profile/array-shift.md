# SHIFT IF TRUE Profile

## 场景与运行

`tests/profile/ArrayShiftProfile.cpp`，目标 `profile-array-shift`：

```bash
profile-array-shift.exe 100 1000 16
```

每场景编译一次、执行 100 次 Run，每次 1000 步，SAVEPER 等于总时长，仅保存首尾两点。最右维固定为 8 个 cohort，每个 DT 都真实执行一次移动。包含标量 Euler、标量 RK4、16 个外层数组组的 RK4，以及官方常见 `population[G,1]` 起始下标形式。输出编译/运行耗时、每步/批次耗时、实际移动批次数、checksum 和 C++ 全局分配计数。

## 最终结果

| 场景 | 运行 ms/100 次 | ns/批次 | 每 Run 移动批次 | checksum | 分配次数 | 分配字节 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Euler full reference | 73.6372 | 736.372 | 1000 | 9 | 200379 | 8025008 |
| RK4 full reference | 199.988 | 1999.88 | 1000 | 9 | 900310 | 36023344 |
| RK4 16 组 full reference | 719.655 | 449.784 | 16000 | 144 | 1300610 | 52035344 |
| RK4 16 组起始下标 | 869.826 | 543.641 | 16000 | 144 | 1300610 | 52035344 |

两种多维写法的 checksum 和分配完全相同，均完成相同批次数。`population[G,1]` 相对 full reference 的总耗时增加约 20.9%，该数值只比较 SHIFT IF TRUE 的两种目标写法，不是普通数组操作或重构前后 master 的性能回退。差异来自每个完整 DT、每个输出元素重新解析起始下标；没有证据表明额外数组分配导致差异。

提交逻辑抽成普通内部链接函数后，无 SHIFT 的普通标量 Euler 三轮为 289.474、284.825、283.071 ms，中位数 284.825 ms，与原基线 285.066 ms 基本一致；标量 RK4 中位数为 770.356 ms，原基线为 768.771 ms。大 lambda 版本的可复现标量 Euler 回退已消除，详细对照见 [标量 Euler 差异定位](../history/2026-12-02-scalar-euler-regression-done.md)。

## 热点审查与边界

- cond/size/accum/inval 只在完整 DT 求值一次；普通 Euler/RK 阶段只读输出缓存，没有逐阶段移动。
- 目标通过 COW 分离后再写，历史数组测试确认旧值不被反写；INTEG 同时同步内部状态。
- full reference 的选择解析不遍历下标 AST；显式起始下标按当前协议重复解析。当前尚未建立静态选择映射，也未实施性能优化。
- 后续若优化，可把编译期固定的选择信息移入 ArrayShiftPlan，但必须先与当前结果做同场景对照，并保留动态下标、不同维序和错误行为。是否开展该优化由用户审核决定。

PLE/PySD 不支持 SHIFT IF TRUE，正确性使用官方协议推导的黄金数组、历史不变性和持久化回归验证。

普通 Stock/Flow 与直接 INTEG 的 master/候选对照见 [ArrayShift 前后 Stock/Flow 与 INTEG 对照](array-shift-integ-flow-comparison.md)。

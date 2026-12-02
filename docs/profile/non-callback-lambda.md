# 非 callback Lambda 清理 Profile

## 范围与运行

对照 `master` 的 `d73e7c2` 与 `refactor/non-callback-lambdas`。改动仅将 `src/` 中非 callback lambda 抽成普通函数，不改变算法、执行顺序或状态布局；测试和 profile 脚手架不在清理范围内。

```bash
profile-simulation.exe 1000
profile-array-shift.exe 100 1000 16
```

`profile-simulation` 独立执行三轮，每轮包含 1000 次 Run、每次 1000 步。数组 Euler 每轮为 1600 万元素步。基线原始输出为 `ordinary-function-r1.txt` 至 `r3.txt`，候选为 `non-callback-lambda-r1.txt` 至 `r3.txt`；SHIFT 输出为 `non-callback-lambda-array-shift.txt`。

## 同场景结果

| 场景 | 基线中位数 ms | 候选中位数 ms | 变化 |
| --- | ---: | ---: | ---: |
| 标量 Stock/Flow Euler | 284.825 | 284.185 | -0.22% |
| 标量 Stock/Flow RK4 | 770.356 | 752.404 | -2.33% |
| 16 元素 Euler | 2291.50 | 2269.74 | -0.95% |
| SHIFT Euler | 73.6372 | 72.5007 | -1.54% |
| SHIFT RK4 | 199.988 | 195.647 | -2.17% |
| SHIFT 16 组 full reference | 719.655 | 704.620 | -2.09% |
| SHIFT 16 组起始下标 | 869.826 | 852.218 | -2.02% |

标量 Euler 候选三轮为 287.743、283.213、284.185 ms；RK4 为 752.404、751.844、755.176 ms；16 元素 Euler 为 2256.26、2269.74、2273.91 ms。所有场景 checksum 与基线一致，SHIFT 的移动批次数、分配次数和分配字节也完全一致。

## 热点与代码布局审查

- `SimulationRunner::run()` 中保存后本地调用的 lambda 已全部移除；变量求值、任务调度、缓存值、Queue、INTEG 和 ArrayShift 都是普通函数，状态经显式参数或只含显式引用的内部 Runtime 传递。
- `evaluateVariable` 普通函数为 `0x11b0`，原 lambda 为 `0x11e0`；`evaluateScheduled` 为 `0xa20`，原 lambda 为 `0xa50`。
- `run()` 自身大小由 `0x8680` 变为 `0x92f0`，说明其它普通函数仍存在不同的内联和布局结果；不能仅凭符号大小判断性能。同场景测量没有回退，因此不再据此追加优化。
- 普通标量 Euler 基本持平，RK4、数组和 SHIFT 场景在本组测量中略有改善。该结果用于确认结构清理未造成明显回退，不把波动包装成独立优化收益。
- 生产代码扫描仅剩排序比较器和 Qt 剪贴板 callback；`std::function` 仅保留在 callback 接口与命令类型中。

详细过程见 [非 callback Lambda 清理计划](../history/2026-12-02-non-callback-lambda-refactor-done.md)。

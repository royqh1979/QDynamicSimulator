# 简单 Vensim 函数 Profile

## 场景与命令

```bash
profile-builtins.exe 1000000 16
profile-integrated-state.exe 100 1000 16
```

基线为当前 `master` 的 `4ab3899`。候选为 `feature/simple-vensim-functions`，实现 POWER、MODULO、SUPPLY AT PRICE 及 MDL 规范化修正。每个 INTEG 场景独立执行三轮，比较中位数；校验和、状态数与分配规模保持不变。

## 函数执行与读取次数

| 场景 | 总耗时 ms/100 万次 | ns/次 | checksum | 每次变量读取 |
| --- | ---: | ---: | ---: | ---: |
| POWER(input, 1.25) | 1155.0223 | 1155.022 | 243.71498254134363 | 1 |
| MODULO(input, 3) | 414.2943 | 414.294 | 16 | 1 |
| SUPPLY_AT_PRICE | 1200.7681 | 1200.768 | 68 | 2 |

每个参数只求值一次。POWER 的非整数指数按官方 EXP/LN 协议计算，MODULO 与现有 `%` 独立，SUPPLY 与 DEMAND 共用批维度处理。没有新增状态、历史复制或重复遍历。

## 基础 INTEG 对照

| 场景 | master 中位数 ms | 候选中位数 ms | 变化 |
| --- | ---: | ---: | ---: |
| 标量 Euler | 43.9296 | 44.7906 | +1.96% |
| 16 元素 Euler | 415.3827 | 426.4061 | +2.65% |
| 标量 RK4 | 144.5386 | 144.6863 | +0.10% |
| 16 元素 RK4 | 1657.0239 | 1705.4133 | +2.92% |

所有变化均低于 3% 停止线，数组 RK4 最接近阈值，保留原始结果供后续审查，不将其描述成性能收益。旧基线中 RK4 曾出现 7–8 秒环境异常，未用于结论；上表使用从 `4ab3899` 独立 worktree 重新构建并测量的三轮基线。

原始输出保存在 `/r/profile-power-modulo/`：`master-baseline-r1.txt` 至 `r3.txt`、`candidate-r1.txt` 至 `r3.txt`、`builtins.txt`。实施过程见 [简单 Vensim 函数计划](../history/2026-12-02-simple-vensim-functions-done.md)。

# QueueState Profile

## 场景与运行

`tests/profile/QueueStateProfile.cpp`，目标 `profile-queue-state`：

```bash
profile-queue-state.exe 100 1000 16
```

包含 Euler、RK4、16 元素动态 quant（`10*N`）和 16 元素标量 quant（`10`）。每场景 100 次 Run、每次 1000 步、4 个年龄分箱，SAVEPER 等于总时长，仅保存首尾两点。记录编译/运行耗时、每步纳秒、分箱数和 checksum。

## 初次问题与修正

初次动态 quant 场景为 16904.9 ms/100 次。gprof 和分阶段计时显示，`queueAgeAverage` 在每个数组元素上重新求值 `10*N`，导致同一公式每个 DT 重复 16 次数组表达式求值。

已将 quant/min/max 求值及 ArrayElementView 创建提升到每次公式求值一次，再逐元素读取。常见同布局参数按 flat 直接读取，异布局仍使用原映射。数值结果、年龄分布和提交次数不变。

最终无插桩结果：

| 场景 | 运行 ms/100 次 | ns/步 | checksum |
| --- | ---: | ---: | ---: |
| Euler | 207.284 | 2072.84 | 14 |
| RK4 | 348.645 | 3486.45 | 14 |
| 数组动态 quant | 8479.32 | 84793.20 | 12173.5 |
| 数组标量 quant | 4503.88 | 45038.80 | 12224 |

动态 quant 从约 16905 ms 降至 8479 ms，约减少 50%。标量 quant 对照说明通用数组表达式求值仍有独立成本；Queue 分箱推进和查询也有自身开销。没有把全部剩余时间都归因于 Queue 算法，不继续做无热点依据的优化。

`queue_array_scalar_quant` 只是区分通用表达式成本的补充场景，未替代动态 quant 测试。所有场景 checksum 一致。PySD 和 Vensim PLE 均不支持 QUEUE FIFO，因此正确性采用官方协议推导的解析分布和黄金结果，而不是伪造外部对照。

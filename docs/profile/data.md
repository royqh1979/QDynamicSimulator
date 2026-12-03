# Data 原始序列与取数 Profile

## 工具与场景

工具为 `tests/profile/DataProfile.cpp`，目标 `profile-data`：

```bash
profile-data.exe 10000
```

每个场景使用 64 个严格递增的时间点、10000 次读取，分别覆盖 Interpolate、HoldBackward、LookForward、Raw 和 16 元素数组插值。工具输出总耗时、ns/iteration、checksum、分配次数和分配字节，并使用独立朴素查找与线性插值对照每次结果。

## 最终十轮中位数

| 场景 | 总耗时 ms | ns/次 | 分配次数 | 分配字节 |
| --- | ---: | ---: | ---: | ---: |
| interpolate | 0.09335 | 9.335 | 1 | 24 |
| hold_backward | 0.08620 | 8.620 | 0 | 0 |
| look_forward | 0.08610 | 8.610 | 0 | 0 |
| raw | 0.06680 | 6.680 | 0 | 0 |
| array_interpolate | 0.85295 | 85.295 | 14766 | 590640 |

标量 interpolate 的一次 24 字节分配来自结果输出流，不是 Data 热路径。数组插值仅在需要产生新数组时分配，精确样本读取不复制底层数组；没有额外 NA 预扫描或逐次 DataSeries 深拷贝。

## 派生 DataCompiler

`derived_compile` 使用两个 64 点原始序列，以及普通派生、链式派生、TIME SHIFT、CUMULATE 和 X IF MISSING。三轮中位数为 1390.831 ms/10000 次完整编译，即 139083.1 ns/次；checksum 为 8320，分配 4100000 次、377200000 字节。原始结果为 `/r/profile-data-derived-r1.txt` 至 `r3.txt`。

## 结论

首版采用二分定位和局部缺失跳过，没有证据需要增加运行期游标、名称查找或额外缓存。原始输出保留为 `/r/profile-data-r1.txt` 至 `r10.txt`；DataPlan、Euler/RK4、Run 隔离、派生 DAG 和 QDS/MDL 正确性由正式测试覆盖。

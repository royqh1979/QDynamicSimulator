# DELAY CONVEYOR Profile

## 场景与运行

`tests/profile/ConveyorProfile.cpp`，目标 `profile-conveyor`：

```bash
profile-conveyor.exe 100 1000 16
```

每场景 100 次 Run、1000 步、4 阶连续 Level、leak=0.1，SAVEPER 等于总时长，仅保存首尾两点。包含 Euler、RK4 和 16 元素数组。记录编译/运行耗时、每步纳秒、阶数和 checksum。

## 结果

| 场景 | 运行 ms/100 次 | ns/步 | checksum |
| --- | ---: | ---: | ---: |
| Euler | 75.6088 | 756.088 | 9.84159 |
| RK4 | 263.429 | 2634.29 | 9.84159 |
| 数组 | 6185.11 | 61851.10 | 84384.8 |

初始化按 profile 归一化，input/ctime/leak 分阶段采样，所有 Level 同时泄漏。无泄漏时总量守恒；非零泄漏时包括新 input 的全部 Level 均衰减。未观察到重复初始化或重复 profile 归一化。

PySD 和 Vensim PLE 不支持 DELAY CONVEYOR，正确性使用官方方程推导的解析解、总量和泄漏验证，未伪造外部对照。

# DEPRECIATE 验证与 Profile

## 工具与固定负载

工具为 `tests/profile/DepreciationProfile.cpp`，目标 `profile-depreciation`：

```bash
profile-depreciation.exe 100 1000
```

每个场景编译 100 次并执行 100 个 Run，每个 Run 1000 个 DT。环境为 Windows 11、MinGW GCC 8.1.0、Qt 5.15.18 static Release，直接运行 Release 可执行文件。

- `straight_scalar_euler/rk4`：dtime=60、fisc=12、init=1 的恒定稳态直线折旧。
- `schedule_scalar`：40/15/15/15/15 百分比 schedule 及对应稳态资产。
- `straight_array_16`：16 个独立 owner 元素的稳态直线折旧。

输出包含编译/Run 分阶段耗时、求值和输入采样次数、财期滚动、初始化、C++ 分配次数/字节和 checksum。

## 两轮结果

调用计数和分配数两轮完全一致。

| 场景 | Run ms 第 1/2 轮 | 求值 | 输入采样 | 财期滚动 | 分配 | 字节 | checksum |
| --- | --- | ---: | ---: | ---: | ---: | ---: | --- |
| straight_scalar_euler | 33.4306 / 34.2299 | 100200 | 100200 | 8300 | 101 | 14424 | 约 1 |
| straight_scalar_rk4 | 91.1208 / 92.8263 | 400200 | 100200 | 8300 | 100 | 14400 | 约 1 |
| schedule_scalar | 111.4309 / 113.5446 | 100200 | 100200 | 8300 | 200500 | 8044800 | 1 |
| straight_array_16 | 102.6529 / 107.1569 | 1603200 | 1603200 | 132800 | 200600 | 8034400 | 约 16 |

RK4 求值约为 Euler 四倍，但输入采样和财期滚动次数完全相同，证明中间阶段没有重复提交。1000 步含 83 个完整财期边界，乘以 100 Run 为 8300；数组场景为 16 倍。非均匀 schedule 的额外耗时来自每步五个年龄层的读取及输出历史，分配主要来自 Run 历史而非共享状态副本。

## 正确性覆盖

`test-state-functions --suite=TestDepreciation` 覆盖：

- 直线折旧逐财期增长、init 稳态、单期投资 N 期完全折旧；
- 非均匀 schedule、百分比归一化、直接稳态资产、fs 偏移和完全折旧；
- owner 数组、宏、Euler/RK4、跨多个财期 DT、短末步和多 Run 隔离；
- 非根部、非法财期、负/零和 schedule、非零标量 init、非首元素下标；
- STRAIGHTLINE 与 BY SCHEDULE 的 MDL 导入及原生 QDS 公式往返。

公开资料没有完整数值输出文件；预期值由独立财期资产滚动、解析结果和总折旧守恒得到，不宣称存在 PySD/Vensim 逐点参考。正式断言同时检查 RK4 输入采样不增加、财期滚动次数一致。

## 基础 INTEG/NPV 对照

从功能前 `master` 建立独立 Release worktree，使用相同编译器和 Qt 运行 `profile-integrated-state.exe 100 1000 16`。首轮标量 Euler 出现候选 +4.9% 而数组/RK4 均更快的混合波动，随后以场景过滤器交替复测：

| 场景 | 基线 ms | 当前 ms | checksum |
| --- | ---: | ---: | --- |
| 标量 INTEG Euler | 45.6496 | 45.6169 | 相同 |
| 16 元素 INTEG Euler | 426.6324 | 422.3745 | 相同 |

两轮分配数和字节相同，复测没有稳定回退。NPV/NPVE 的数值 checksum 也与既有参考完全一致；首轮混合波动不作为收益或回退归因。

最终 Release 与 Debug 均构建 `all-test-targets`，CTest 各 30/30 通过；`git diff --check` 通过。临时基线 worktree 和构建目录已清理，标准 Release/Debug 构建目录保留。

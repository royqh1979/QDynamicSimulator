# 外部文本数据加载 Profile

## 工具与固定场景

工具为 `tests/profile/ExternalDataProfile.cpp`，目标 `profile-external-data`：

```bash
profile-external-data.exe 10000
```

输入为 QTemporaryDir 中一份 UTF-8 CSV，含 64 个时间点。每轮 10000 次完整加载；`shared_8_load` 每次有 8 个 DataVariable 读取同一来源。输出总耗时、归一化耗时、checksum、实际文件读取数和解析数。`plan_run` 在同一 Plan 上执行 10000 个 64 步 Run。

三轮原始输出为 `/r/profile-external-data-r1.txt` 至 `r3.txt`。

| 场景 | 总耗时中位数 ms | μs/次 | 文件读取 | 文件解析 |
| --- | ---: | ---: | ---: | ---: |
| 单 Data 加载 | 382.6922 | 38.269 | 10000 | 10000 |
| 单 Data + 取消检查 | 384.4311 | 38.443 | 10000 | 10000 |
| 8 Data 共享加载 | 1136.4227 | 113.642 | 10000 | 10000 |
| 编译后 Run | 147.8987 | 14.790 | 0 | 0 |

取消检查的中位数差约 0.45%，没有明显额外分配或重复解析。8 个 Data 共享时，每次编译仍只读、解析文件一次；checksum 为 16640，是单 Data 2080 的 8 倍。Run 不进入外部加载器，读取和解析计数为 0。

## 基础仿真回归

基线为 master 合并提交 `60d26e1` 的独立 Release worktree，当前与基线使用相同 MinGW GCC 8.1.0、Qt 5.15.18 静态 Release。`profile-simulation 1000` 先交替三轮；RK4 首轮中位数出现约 +3.53% 的暂时差异，但两边自身波动同量级，因此保留原始结果并增加两轮反向顺序、轮次间 2 秒冷却，不归因于代码。

五轮中位数：

| 场景 | 基线 ms | 当前 ms | 变化 |
| --- | ---: | ---: | ---: |
| 标量 Euler | 293.481 | 293.982 | +0.17% |
| 标量 RK4 | 772.908 | 778.543 | +0.73% |
| 16 元素数组 Euler | 2322.690 | 2313.700 | -0.39% |

checksum 均保持一致，没有超过 3% 的稳定回退。原始输出为 `/r/external-baseline-simulation-r1.txt` 至 `r5.txt` 与 `/r/external-candidate-simulation-r1.txt` 至 `r5.txt`。本功能没有进行生产性能优化，不需要额外 history 优化计划。

## 正确性门禁

专项 `test-io --suite=TestExternalData` 覆盖横向/纵向、CSV 引号和转义、TAB、BOM、非法 UTF-8、空值 NA、路径、格式、重复时间、同文件去重、取消、QDS、旧 Plan/历史 Run 隔离和 SimulationController 目录传递。VDF、Excel、普通字符串公式和未审计的数组统计查询明确拒绝；DIRECT 多维数组及数组 AT TIME/BETWEEN TIMES 由独立专项覆盖。

最终 Release 后 Debug 的 all-test-targets 与 CTest 均为 26/26 通过。此前 Release 的 Windows 剪贴板占用曾使既有 `pngExportAndClipboard` 失败，环境恢复后未经修改即通过，不计为本功能回归。

## DAT 导入 API

DAT 使用同一文档工具集之外的独立 `profile-dat` 入口：

```bash
profile-dat.exe 10000
```

输入为 8 个变量，每个变量两个 32 点块，共 512 个样本。每轮执行 10000 次真实文件导入，普通和取消检查各三轮。输出总耗时、归一化耗时、checksum、文件读取数和变量块数。

| 场景 | 总耗时中位数 ms | ms/次 | checksum | 读取数 | 合并块数 |
| --- | ---: | ---: | ---: | ---: | ---: |
| DAT 导入 | 97585.5951 | 9.759 | 18432 | 10000 | 160000 |
| DAT 导入 + 取消检查 | 98560.8348 | 9.856 | 18432 | 10000 | 160000 |

取消检查的中位数差约 1.0%。每轮读取和合并次数符合输入，未进行生产性能优化；该场景主要作为可重复基线，不把包含真实磁盘 I/O 的耗时归因于某个解析函数。原始输出为 `/r/profile-dat-r1.txt` 至 `r3.txt`。

DAT 测试覆盖普通两列、关系行、重复变量合并、NA、非法数值、非有限/重复/递减时间、数组和 Time Base 拒绝、取消、DataVariable 写入及 QDS 往返。DAT 完成后 Release 与 Debug 全量 CTest 均为 27/27 通过。

## DIRECT 多维数组

`profile-external-data.exe 10000` 新增 16 元素、64 时间点的 CSV。`direct_array_16_load` 每轮真实读取并解析文件，`array_16_plan_run` 复用一个 Plan 执行 64 步 Run：

| 场景 | 候选第 1 轮 ms | 候选第 2 轮 ms | checksum | 文件读取/解析 |
| --- | ---: | ---: | ---: | --- |
| direct_array_16_load | 1645.8796 | 1641.8129 | 40960 | 10000/10000 |
| array_16_plan_run | 163.5088 | 164.1617 | 1144 | 0/0 |

原标量 direct_load、取消检查、shared_8_load 和 plan_run 的 checksum、读取/解析次数均保持不变。数组加载每轮只读并解析一次文件，编译后的数组 Run 零文件 I/O。专项测试使用公开 `sales[round,shape]` 行主序示例，并覆盖纵向部分 NA、精确点和不同元素使用不同时间锚点的插值；Core 另有错误布局与标量混入数组的拒绝测试。

最终 Release 与 Debug 均构建 `all-test-targets`，CTest 各 31/31 通过；`git diff --check` 通过。

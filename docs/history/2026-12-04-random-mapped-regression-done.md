# RANDOM 扩展 mapped 分派性能复核

创建时间：2026-12-04 08:35:16 +0800

## 目标与范围

用户要求 LOG/RANDOM 批次不得影响既有函数和计算性能。固定在 `feature/log-random-batch` 和现有 Release/Debug 构建目录完成分析，不改变随机算法、参数、取样顺序、Stream ID 或历史结果，不合并主线、不推送。

固定 Release 工具为 `profile-simulation 1000`，重点使用直接求值微基准、原五函数组合、framework、Euler/RK4、数组、时间输入和宏场景。所有 checksum 必须保持。

## 初始异常与定位

初始 A/B 中，`evaluation_random` 的 master 中位数约 65.18 ns，候选约 219.51 ns；原五函数组合中位数由 820.611 μs 增至 863.392 μs。保留三轮原始输出，不以环境噪声解释差异。

反汇编确认旧 RANDOM 仍进入相同采样循环。曾按 lambda 序号误读 EXPRND 实例，随后以实际调用点定位到 RANDOM 的第 6 个 lambda；强制内联和恢复专用 `mappedFunction` 的试验均未作为修复保留。

关键异常是两种实现的 `evaluation_random` checksum 都为 0，而完整 Run 的随机 checksum 正常。GDB 在直接求值返回点确认标量结果为 0。根因位于 profile 本身：`makeCall()` 返回 `BuiltinCallNode`，原代码却把结果保存为 `BoundCallNode`，发生对象切片；`Evaluator::call()` 随后按 `BuiltinCallNode` 读取已不存在的签名成员，形成未定义行为。因此旧直接微基准的耗时和 3.4 倍差异均无效。

将两个微基准节点改为 `BuiltinCallNode` 后，首次有效测量为：master 43.0897 ns、候选 41.9995 ns，二者 checksum 均为 5002530.8079725802。该修复只改变 profile，不改变生产求值语义；计时外的非零/有限 checksum 门禁保留该验证场景。

## 分派顺序复核

有效微基准恢复后，原五函数组合仍有约 4–6% 的轮次差异。将五个既有随机函数放在扩展 RANDOM 分支之前，使既有调用先命中原分支；这是唯一保留的生产代码调整。没有新增平行求值器，也没有改变任何分布计算。

最终三轮重排候选与五轮 master 同目录对照的主要中位数如下；完整原始输出保留在构建目录的 `random-valid-*.txt`。

| 场景 | master 中位数 | 最终候选中位数 | 变化 |
| --- | ---: | ---: | ---: |
| 直接 RANDOM | 43.4554 ns/次 | 42.2549 ns/次 | -2.76% |
| 五函数 `simulation_random_functions` | 827.883 μs/Run | 825.877 μs/Run | -0.24% |
| 五函数 breakdown `all` | 832.6426 μs/Run | 841.8146 μs/Run | +1.10% |
| framework_1 | 234.3124 μs/Run | 221.6814 μs/Run | -5.39% |
| framework_5 | 347.9488 μs/Run | 358.9196 μs/Run | +3.15% |
| Euler | 318.876 ms | 296.918 ms | -6.89% |
| RK4 | 839.339 ms | 815.547 ms | -2.83% |
| 数组 Euler | 2389.17 ms | 2333.14 ms | -2.35% |
| 时间输入函数 | 597.661 ms | 596.814 ms | -0.14% |
| 宏求值 | 289.462 ms | 280.847 ms | -2.98% |

`all` 和 framework_5 的轮次范围相互重叠，未见稳定同向回退；其余场景没有稳定性能损失。随机结果、框架结果、Euler/RK4、数组、时间和宏 checksum 全部不变。

## 验证与收尾

- Release `all-test-targets` 构建成功；核心、I/O、模拟器 Controller 和资源测试通过。`editor-commands` 仅 `pngExportAndClipboard` 因 Windows `OpenClipboard` 占用失败，直接带 `QT_FORCE_STDERR_LOGGING=1` 复跑确认其余 77 个 TestEditor 用例通过。该已知剪贴板环境问题不属于本批次，不作处理。
- Debug `all-test-targets` 构建成功。首次 CTest 因缺少动态 Qt/MinGW 运行路径全部以 `0xc0000135` 在启动前退出；补齐 `D:/qt/qt5-debug-64/bin`、`D:/qt/mingw64/bin` 及 offscreen/font 环境后，31/31 全部通过。
- 最终结果和测量前提写入 `docs/profile/random-functions.md`。只提交当前功能分支，不合并、不推送。

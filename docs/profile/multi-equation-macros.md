# 多公式宏性能验证

## 场景与命令

`profile-output-parameters` 在现有无输出、带输出和 DELAYP 场景外，增加内部变量及“内部变量+输出”场景，覆盖 Euler/RK4、编译/运行、checksum 和分配计数。

```bash
cmake --build <RELEASE_BUILD_DIR> --target profile-output-parameters --parallel
<RELEASE_BUILD_DIR>/tests/profile/profile-output-parameters.exe 1000 1000
<RELEASE_BUILD_DIR>/tests/profile/profile-output-parameters.exe 1000 1000 macro_with_output
```

分阶段计时使用独立构建目录，不在正常 Release 上覆盖：

```bash
cmake -S . -B <TIMING_BUILD_DIR> -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=<QT_PREFIX> -DCMAKE_CXX_FLAGS_RELEASE="-O3 -DQDS_PROFILE_MACRO_TIMING"
cmake --build <TIMING_BUILD_DIR> --target profile-output-parameters --parallel
<TIMING_BUILD_DIR>/tests/profile/profile-output-parameters.exe 1000 1000 macro_with_output
```

基线为合并提交 `64902ae` 的 ValueArena/固定状态实现；候选使用统一 MacroEquation、局部 DAG 和 ValueSlot 输出。两边均为 Windows 11、GCC 8.1.0、Qt 5.15.18 静态 Release。详细修正过程见 [重构记录](../history/2026-11-30-multi-equation-macros-done.md)。

## 最终三轮结果

| 场景 | 基线三轮 ns/步 | 候选三轮 ns/步 | 均值变化 |
| --- | --- | --- | ---: |
| 无输出宏 | 254.952 / 263.197 / 263.040 | 256.847 / 262.925 / 263.044 | +0.2% |
| 带输出宏 | 299.795 / 301.380 / 297.071 | 315.611 / 314.359 / 306.681 | +4.3% |
| DELAYP Euler | 464.467 / 469.813 / 464.511 | 443.737 / 442.873 / 448.857 | -4.5% |
| DELAYP RK4 | 1861.800 / 1905.579 / 1896.132 | 1752.448 / 1745.924 / 1800.752 | -6.4% |

新场景没有旧实现可比，候选均值用于后续回归：

| 场景 | 候选均值 ns/步 | checksum |
| --- | ---: | ---: |
| 内部变量 Euler | 328.677 | 24 |
| 内部变量+输出 Euler | 357.040 | 35 |
| 内部变量 RK4 | 972.457 | 24 |
| 内部变量+输出 RK4 | 1088.674 | 35 |

无输出路径没有明显回退。带输出路径最终三轮均值为 299.416→312.217 ns/步，约 4.3% 回退，不归入无输出成本。DELAYP 的改善来自移除旧输出引用栈，不与多公式局部计算混合解释。

带输出回退经过同场景过滤和分阶段计时定位。修正前同一 `macro_with_output` 五轮普通 Release 均值为 292.708→309.553 ns/步（约 +5.8%），checksum 不变。此前混合负载的 gprof 推断已撤回。

专用 `QDS_PROFILE_MACRO_TIMING` 构建以 `__rdtsc()` 累计各阶段，三轮平均 cycles/调用：

| 阶段 | 基线 | 候选 | 差异 |
| --- | ---: | ---: | ---: |
| 参数求值 | 66.067 | 50.066 | -16.001 |
| 帧/条目建立 | 16.790 | 22.970 | +6.180 |
| 主公式及结果处理 | 48.381 | 59.961 | +11.580 |
| 输出公式 | 29.975 | 31.194 | +1.219 |
| 输出写回 | 20.867 | 28.884 | +8.017 |
| 整个 invoke | 329.687 | 353.106 | +23.419 |

实际差异分布在主结果暂存、输出写回和条目建立，参数求值反而改善。没有单一 Lookup、分配或内联根因。计时代码仅在显式宏开关下编译，普通 Release 不包含。

首轮简单宏曾出现约 11% 回退，因为主返回被写入 StackEntry 后再复制到 EvaluationResult，且所有宏都遍历局部定义。最终将主返回移出局部条目，并按编译结构生成单公式、多个无输出定义、多个带输出定义三种模板实例；无输出单公式恢复基线。没有通过修改测试或删除回退轮次获得该结果。

上述分阶段数据是修正前候选的定位证据，不作为最终普通 Release 的替代计时。最终普通 Release 三轮同机交替测量中，两边 checksum 均为 33；基线每轮分配 11000 次，候选为 10000 次。最终仍有约 4.3% 回退，现有证据不能归因于单一热点，不再追加未经测量支持的根因。

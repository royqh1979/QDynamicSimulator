# 宏静态展开正确性与性能记录

## 范围与可重复命令

环境：Windows 11、MinGW GCC 8.1.0、Qt 5.15.18、Release。所有性能程序直接运行，不在调试器中计时。

```bash
cmake --build <RELEASE_BUILD_DIR> --target profile-formula profile-output-parameters profile-integrated-state profile-array --parallel
<RELEASE_BUILD_DIR>/tests/profile/profile-formula.exe 1000
<RELEASE_BUILD_DIR>/tests/profile/profile-output-parameters.exe 1000 1000
<RELEASE_BUILD_DIR>/tests/profile/profile-integrated-state.exe 100 1000 16
<RELEASE_BUILD_DIR>/tests/profile/profile-array.exe 100000 16
python tests/reference/generate_static_macro_states.py
```

输出分别包含 compile/run 或 analysis/expansion/evaluation 阶段、总耗时、归一化耗时、checksum 和分配计数。以下运行数据均为三轮同场景结果及均值；没有用单次最好结果代替结论。

## PySD 正确性基准

`tests/data/static-macro-states.mdl` 覆盖两个独立 VSMOOTH、嵌套三分支、IF、数组元素、INITIAL、SAMPLE IF TRUE 和同参数非宏 DELAY1。`tests/reference/generate_static_macro_states.py` 使用 PySD 3.14.2 生成 `tests/data/static-macro-states-output.csv`，`test-io --suite=TestSimulationResults staticMacroStatesModel` 逐时刻比较。

主要参考序列：

| 场景 | t=0 / 1 / 2 |
| --- | --- |
| VSMOOTH(STEP(3,1),2) | 0 / 0 / 1.5 |
| VSMOOTH(STEP(5,1),2) | 0 / 0 / 2.5 |
| 嵌套三分支合计 | 0 / 0 / 9 |
| IF 分支中的状态 | 0 / 0 / 1.5 |
| 数组两个元素 | 0,0 / 0,0 / 1.5,2.5 |
| INITIAL(TIME) | 0 / 0 / 0 |
| SAMPLE IF TRUE(TIME>0,TIME,0) | 0 / 1 / 2 |
| DELAY1(1,2) | 1 / 1 / 1 |

PySD 3.14.2 的宏内 DELAY1 生成代码存在 `time_step` 未定义错误，带输出宏调用也无法解析。因此 DELAY1 使用同参数非宏 PySD 结果，带输出状态宏使用 QDS 语义测试；不声称这些场景由 PySD 直接验证。RK4 使用展开宏与等价直接 INTEG 的一致性测试，积分内核另由既有 RK4 基准验证。

## 编译期热点与修正

首轮 `profile-formula 1000` 发现普通宏展开 1093.33 µs/源公式、嵌套宏展开 3650.56 µs/源公式。代码审查确认每次 `appendVariable()` 都全量 `reindex()`，总工作量为 O(N²)。改为新增变量时只 insert 对应 ID/nameKey 索引项，原始变量在登记前写入最终身份；StateSlot/ArrayLayout 仍在展开后统一分配。

| 指标 | 修改前 µs/源公式 | 修改后三轮 µs/源公式 | 三轮均值 |
| --- | ---: | --- | ---: |
| macro_expansion | 1093.33 | 2.3871 / 2.4925 / 3.1752 | 2.6849 |
| macro_nested_expansion | 3650.56 | 5.9507 / 5.8330 / 5.7918 | 5.8585 |

checksum 分别保持 12000 和 4000。该修正只消除重复全表重建，不改变变量布局、执行顺序或求值结果。

## 展开宏与直接公式运行对照

`profile-output-parameters 1000 1000` 的三轮均值：

| 场景 | 展开宏 ns/步 | 历史运行时宏基线 ns/步 | 分配数/Run |
| --- | ---: | ---: | ---: |
| 无输出宏 Euler | 227.520 | 292.305 | 10 |
| 单输出宏 Euler | 286.450 | 334.445 | 14 |
| 内部变量 Euler | 271.946 | 328.677 | 13 |
| 内部变量+输出 Euler | 334.983 | 357.040 | 17 |
| 无输出宏 RK4 | 693.709 | 1238.018 | 10 |
| 单输出宏 RK4 | 883.873 | 1473.455 | 14 |

这些对照包含执行栈和状态布局等中间演进，不能把全部差异只归因于静态展开。当前无输出宏与等价直接公式相比仍有额外参数和结果变量计算，不能据此宣称宏没有运行成本。

## 状态宏与等价 INTEG 对照

`profile-integrated-state 100 1000 16` 使用相同输入和 Euler/RK4，对比 `VSMOOTH(input,2)` 与 `INTEG((input-output)/2,input)`。SAVEPER 等于总时长，checksum 逐项一致。

| 场景 | 直接 INTEG ns/元素步 | 状态宏 ns/元素步 | 均值变化 |
| --- | ---: | ---: | ---: |
| 标量 Euler | 381.599 | 451.685 | +18.4% |
| 16 元素 Euler | 717.936 | 960.676 | +33.8% |
| 标量 RK4 | 1331.749 | 1592.862 | +19.6% |
| 16 元素 RK4 | 2873.605 | 3847.931 | +33.9% |

状态宏的 input、time 和主返回都是实际展开变量，参与依赖求值和 Run 历史记录；数组还产生对应的 ArrayValue 分配。这是当前可解释的主要额外成本，没有发现类似重复 reindex 的异常重复工作。是否让内部展开变量全部保留用户可见历史属于结果语义选择，不能为消除耗时直接删除或加特判；如要调整需单独设计和审核。

## 其它测量边界

`profile-array` 的 `array_expanded_macro_nested_16` 三轮均值为 7554.153 ns/迭代，每迭代 11 次 C++ 分配。该场景使用测试专用的按需递归展开求值辅助，每次创建派生 Context 和缓存，不代表 SimulationRunner 的生产执行路径，不能据此给生产代码加索引或缓存。生产数组状态成本以上述 IntegratedState 对照为准。

最终 Release 与 Debug 均构建 `all-test-targets all-profile-targets`，CTest 各 18/18 通过。当前没有证据支持继续扩大性能修改；后续若优化内部变量历史或数组分配，应先建立独立设计与对照实验。

## 输出参数引用语义修复

后续审查发现，原实现把输出生产者的公式克隆给目标，导致 produced 与 target 各计算一次。含随机或状态函数的输出因此可能不仅是变慢，还会失去“目标等于生产者”的语义。现改为 `target = Reference(produced)`，保留目标元数据和历史，输出公式只求值一次。

`profile-output-parameters 1000 1000` 修复后三轮均值与修复前同场景均值如下。数值 checksum 全部不变，差异总体较小，不能将本次语义修复包装成显著性能优化。

| 场景 | 修复前 ns/步 | 修复后 ns/步 | 均值变化 |
| --- | ---: | ---: | ---: |
| 无输出宏 Euler | 227.520 | 226.874 | -0.3% |
| 单输出宏 Euler | 286.450 | 285.175 | -0.4% |
| 内部变量+输出 Euler | 334.983 | 338.110 | +0.9% |
| 无输出宏 RK4 | 693.709 | 682.412 | -1.6% |
| 单输出宏 RK4 | 883.873 | 861.317 | -2.6% |
| 内部变量+输出 RK4 | 1015.055 | 1000.819 | -1.4% |

修复后编译均值为：无输出 9.771 µs、单输出 12.772 µs、内部变量+输出 14.775 µs。目标仍保留一次 Reference 读取；是否进一步引入物理槽别名属于独立设计，不在本次修复中实施。

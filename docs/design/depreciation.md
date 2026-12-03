# DEPRECIATE 财期折旧设计

状态：已实现，双配置全量回归为 30/30；性能见 [DEPRECIATE Profile](../profile/depreciation.md)。实现 `DEPRECIATE BY SCHEDULE(str,sch,init,dtime,fs)` 与 `DEPRECIATE STRAIGHTLINE(str,dtime,fisc,init)` 的标量、owner 数组、宏和 Euler/RK4 仿真。公开依据为 [BY SCHEDULE](https://www.vensim.com/documentation/fn_depreciate_by_schedule.html) 与 [STRAIGHTLINE](https://www.vensim.com/documentation/fn_depreciate_straightline.html)。

## 1. 为什么使用独立状态

函数输出同时取决于当前投资流和历史财期资产，不是纯函数，也不是 NPV 的单累计值。每个调用点和 owner 数组元素需要：

- 归一化 schedule 和年龄层转移权重；
- 各年龄层剩余未折旧资产；
- 当前财期累计投资；
- 下一财期边界和当前投资流采样；
- 初始化状态与历史资产折旧率。

新增 `DepreciationNode/Plan` 与 Run 内 `DepreciationState`。Plan 只保存 owner、协议数组布局和引用的 schedule/init 槽；资产、财期和投资采样全部属于 Run。宏展开后的每个实例及数组元素独立，不共享可变状态。

## 2. 统一资产滚动协议

BY SCHEDULE 的 sch 为长度 N 的非负有限数组，归一化为 `s[i]`，总和必须为 1。财期长度 `fisc=dtime/N`。STRAIGHTLINE 等价于 `s[i]=1/N`，`N=max(1,round(dtime/fisc))`，并将实际 dtime 调整为 `N*fisc`。

定义本期结束后的剩余比例：

```text
r[i] = 1 - sum(s[0..i])
```

历史年龄层在本财期的折旧权重：

```text
w[i] = s[i+1] / r[i]   (i < N-1)
w[N-1] = 1
```

当前输出为：

```text
historical = sum(assets[i] * w[i]) / fisc
output = historical + str * s[0]
```

财期累计投资 C 在边界一次性滚动：

```text
newAssets[0] = C * (1 - s[0])
newAssets[i] = assets[i-1] * (1 - w[i-1])   (i > 0)
```

最老层在边界后归零。该递推使每个财期归并的投资按 s 完整折旧，且输出积分守恒。STRAIGHTLINE 的初始历史资产为：

```text
assets[i] = init * fisc * (N-i-1) / N
```

因此 str 持续等于 init 时输出恒等于 init。BY SCHEDULE 直接读取 init 年龄层资产；稳态初值应为 `str*fisc*r[i]`。无历史资产时允许标量零变量，非零标量或非匹配长度明确拒绝。

公开资料没有给出完整逐点输出文件；验收使用上述资产方程的独立展开、解析财期结果和总量守恒，不伪造 PySD/Vensim 参考序列。

## 3. 参数和引用边界

- 两个函数必须定义整个右端，不允许嵌套在其它表达式中。
- str 当前求值，dtime/fisc/fs/sch/init 仅初始化读取；财期结构建立后不随运行期参数变化重建。
- BY SCHEDULE 的 sch 必须是带下标的变量引用，init 可为同长度带下标变量或标量零变量；Plan 读取其完整底层数组，而非首元素标量。
- schedule 必须非负、有限且总和大于零；dtime/fisc/fs 必须有限，dtime/fisc 为正。
- owner 数组的每个元素独立折旧；str、dtime/fisc/init 可按 owner 布局逐元素读取，schedule 对所有 owner 批次共享。
- 非有限输入、非法布局、零/负财期和状态尺寸错误明确失败。首版不支持 schedule 自身按 owner 批次变化。

## 4. 财期边界与提交

BY SCHEDULE 以 fs 锚定边界，下一边界为 `fs+(floor((time-fs)/fisc)+1)*fisc`；fs 之前使用其前一财期。STRAIGHTLINE 以 INITIAL TIME 锚定。

每次当前求值保存 str 采样并立即返回 `historical+str*s[0]`。完整 DT 提交时按实际 DT 分段累计 `str*segment`；若 DT 跨过一个或多个财期，逐边界滚动资产并继续累计。RK4 中间阶段只读取/复制状态，不推进财期；提交只使用主状态的当前点采样一次，不合并中间阶段投资。

初始化和财期滚动后计算 historical；阶段之间不重算历史资产。短末步、非整数财期起点和 DT 大于财期均按同一分段协议处理。

## 5. 依赖与持久化

str 属于 Caller，当前输出保留其代数依赖；结构参数和 init 属于 Initialization。输出不使用通用 INTEG/Delay 采样，也不增加运行期文件或持久化状态。QDS/MDL 只保存原始公式，Run 历史保存输出，不保存可写内部资产。

## 6. 验证与 Profile

至少覆盖：

1. STRAIGHTLINE 零历史时逐财期增长到稳态，init 稳态保持不变，单财期投资在 N 个财期内完全折旧。
2. BY SCHEDULE 非均匀 schedule 的解析输出、归一化百分比、直接稳态资产、fs 偏移和完全折旧。
3. 标量/owner 数组、宏、Euler/RK4、短末步、跨财期 DT、多 Run 隔离和 QDS/MDL 往返。
4. 非根部、非法财期、负/零和 schedule、非零标量 init、错误数组和非有限输入。
5. 每 DT 只提交一次投资，RK 中间阶段不滚动；财期滚动次数和输入采样次数有正式断言。

独立 `profile-depreciation` 记录标量/数组、均匀/非均匀 schedule、Euler/RK4 的编译与 Run 耗时、滚动次数、输入采样、分配和 checksum，并与基础 INTEG/NPV 对照。完成后执行 Release 后 Debug 全量回归和自我审核，再停止等待评审。

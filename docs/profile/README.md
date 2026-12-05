# 性能 Profile 索引

所有 profile 使用 Release 可执行文件直接运行，不在调试器中计时。构建 `all-profile-targets`，在源码根目录执行：

```bash
cmake --build <RELEASE_BUILD_DIR> --target all-profile-targets --parallel
<RELEASE_BUILD_DIR>/tests/profile/profile-core.exe 10000
<RELEASE_BUILD_DIR>/tests/profile/profile-editor.exe 1000
<RELEASE_BUILD_DIR>/tests/profile/profile-icons.exe
<RELEASE_BUILD_DIR>/tests/profile/profile-formula.exe 1000
<RELEASE_BUILD_DIR>/tests/profile/profile-simulation.exe 1000
<RELEASE_BUILD_DIR>/tests/profile/profile-delay.exe 100 1000 16
<RELEASE_BUILD_DIR>/tests/profile/profile-array.exe 100000 16
<RELEASE_BUILD_DIR>/tests/profile/profile-array.exe 100000 4
<RELEASE_BUILD_DIR>/tests/profile/profile-array-operations.exe 1000000 16
<RELEASE_BUILD_DIR>/tests/profile/profile-array-operations.exe 1000000 4
<RELEASE_BUILD_DIR>/tests/profile/profile-data.exe 10000
<RELEASE_BUILD_DIR>/tests/profile/profile-find-zero.exe 100 1000
<RELEASE_BUILD_DIR>/tests/profile/profile-depreciation.exe 100 1000
<RELEASE_BUILD_DIR>/tests/profile/profile-irr.exe 20 200
<RELEASE_BUILD_DIR>/tests/profile/profile-builtins.exe 1000000 16
<RELEASE_BUILD_DIR>/tests/profile/profile-builtins.exe 1000000 4
<RELEASE_BUILD_DIR>/tests/profile/profile-integrated-state.exe 100 1000 16
<RELEASE_BUILD_DIR>/tests/profile/profile-delay-batch.exe 100 1000 16
<RELEASE_BUILD_DIR>/tests/profile/profile-array-shift.exe 100 1000 16
<RELEASE_BUILD_DIR>/tests/profile/profile-output-parameters.exe 1000 1000
<RELEASE_BUILD_DIR>/tests/profile/profile-lookup-state.exe 1000 1000
<RELEASE_BUILD_DIR>/tests/profile/profile-mdl.exe 50
<RELEASE_BUILD_DIR>/tests/profile/random-samples.exe 20000 > random-samples.csv
python tests/profile/check_random_samples.py random-samples.csv
```

输出以 CSV 为主；MDL profile 另含模型元素数和 warning 数。核心 profile 覆盖创建、连接、ID/nameKey 查找、移动和删除；编辑器 profile 覆盖命令/Scene 创建、点击创建的跟随预览、连接、移动、撤销/重做、空格平移与窗口焦点状态重置、Cloud 轮廓与边界、贝塞尔原始路径裁剪与缓存、Run results 表格绑定与加载刷新、Qt Charts 大结果集绘制/缩放/PNG、空白 Flow 原子创建循环、Flow 双线路径、箭头、名称区域及中心边界几何、直角自动布线点属性、Connector 端点线型、ModelPanel 分类刷新、过滤与选择联动、公式/显示属性对话框、Comment 正文编辑、QDS 保存/打开、XMILE 导出/导入及 SIR 真实模型连续导入。生命周期场景覆盖真实 MainWindow 销毁、Controller/Scene 交替销毁顺序、选中连接线时文档重置和普通 Scene 中独立删除连接端点；`profile-editor 1000` 各执行 100 次。Lock/Slider 场景另执行 1000 次锁定切换、1000 次标量 Literal 更新和 1000 次 Simulation range 编辑，并验证编译修订不增加。

结果记录：

- [核心与编辑器架构基线](sfd-item-architecture.md)。
- [公式分析性能基线](formula-analysis.md)。
- [仿真设置与引擎性能](simulation.md)。
- [标量 Literal 输入、Plan 复用与 Lock/Slider](literal-plan-reuse.md)。
- [应用设置对话框](app-settings.md)。
- [SVG 图标验证与性能](icons.md)。
- [Vensim MDL 导入性能](vensim-mdl.md)。
- [UI 对象生命周期性能与压力验证](object-lifetime.md)。
- [仿真计算热点审查](simulation-hotspots.md)。
- [Delay 分场景热点分析](delay-hotspots.md)。
- [随机函数、统计分布与独立 SciPy 校验](random-functions.md)。
- [延迟、平滑、Fixed 与数组状态性能](delay-functions.md)。
- [Delay 输出/采样拆分性能回退分析](delay-task-split.md)。
- [QueueState 年龄分箱与查询性能](queue-state.md)。
- [DELAY CONVEYOR 连续 Level 与泄漏性能](conveyor.md)。
- [DELAY BATCH 单批次事件与守恒脉冲性能](delay-batch.md)。
- [SHIFT IF TRUE 可写数组移动与下标选择性能](array-shift.md)。
- [ArrayShift 前后 Stock/Flow 与 INTEG 对照](array-shift-integ-flow-comparison.md)。
- [数组堆句柄与元素访问性能](array-values.md)。
- [逻辑行主序与已移除 Canonical 对照](array-storage.md)。
- [ExecutionStack 固定存储性能](execution-stack.md)。
- [内置函数验证与 Profile](builtin-functions.md)。
- [公式节点与函数分派性能](function-dispatch.md)。
- [IntegratedState 验证与 Profile](integrated-state.md)。
- [输出参数与 DELAYP 性能验证](output-parameters.md)。
- [仿真固定状态 Slot 性能](state-slots.md)。
- [ValueArena 对照实验](value-arena.md)。
- [多公式宏性能验证](multi-equation-macros.md)。
- [带输出宏回退分析与输出位置映射](macro-output-overhead.md)。
- [宏引用角色重构性能记录](macro-reference-roles.md)。
- [宏静态展开正确性与性能记录](static-macro-expansion.md)。
- [宏数组参数直接赋值与 COW](macro-array-assignment.md)。
- [Euler 数组直接赋值耗时回退分析](euler-array-assignment-analysis.md)。
- [宏参数维度与 Assignment 修复](macro-argument-dimensions.md)。
- [字面宏展开与整体 Value 执行](literal-macro-expansion.md)。
- [展开公式别名优化](expanded-formula-optimizer.md)。
- [Constant Literal 源 AST 分类](constant-classification.md)。
- [时间输入与 XMILE/Vensim PULSE](time-functions.md)。
- [Lookup 操作与 WITH LOOKUP](lookup-operations.md)。
- [VECTOR ELM MAP 与 VECTOR LOOKUP](vector-map-lookup.md)。
- [VECTOR SELECT](vector-select.md)。
- [VECTOR SORT ORDER / RANK / REORDER](vector-order.md)。
- [INVERT MATRIX](invert-matrix.md)。
- [ALLOCATE BY PRIORITY](allocate-by-priority.md)。
- [ALLOCATE AVAILABLE](allocate-available.md)。
- [ALLOC P / MARKETP](alloc-p-marketp.md)。
- [DEMAND AT PRICE](demand-at-price.md)。
- [ACTIVE INITIAL](active-initial.md)。
- [依赖阶段与循环处理](dependency-phases.md)。
- [非 callback Lambda 清理对照](non-callback-lambda.md)。
- [简单 Vensim 函数与基础 INTEG 对照](simple-vensim-functions.md)。
- [NPV / NPVE 离散递推与基础 INTEG 对照](npv.md)。
- [NA 求值、广播与类型查询去重](na.md)。
- [Safe Division 标量回退专项分析](safe-division.md)。
- [Data 原始序列、派生编译与 GET DATA 查询](data.md)。
- [外部文本数据加载](external-data.md)：CSV/TAB/TXT 读取去重、取消开销、Run 零 I/O 和基础仿真对照。
- [SIMULTANEOUS 迭代任务组](simultaneous.md)：直接/间接环、Euler/RK4、迭代/求值/快照计数及普通模型对照。
- [FIND ZERO 向量求根](find-zero.md)：method 0/1、Broyden/残差/有限差分计数、向量批次和 RK4 快照。
- [DEPRECIATE 财期折旧](depreciation.md)：均匀/非均匀 schedule、财期滚动、RK 采样和分配对照。
- [INTERNAL RATE OF RETURN](irr.md)：财期历史、NPV 求根、NA 和 RK 缓存对照。

`profile-delay` 和 `profile-integrated-state` 的前三个参数依次为运行次数、步数和数组元素数；后者可用第四个可选参数按场景名过滤，并在定义 `QDS_PROFILE_SIMULATION_TIMING` 时输出各执行阶段的 RDTSC 计数。输出编译/运行分阶段 CSV、状态数、checksum 和 C++ 分配计数。`profile-array` 的两个参数依次为求值迭代数和数组大小，分别覆盖身份读取、嵌套宏、广播、普通数组二元、单元素下标及逻辑行主序的异序二元；异序场景同时校验完整输出和分配数。`profile-array-operations` 使用相同参数，进一步测量 ArrayData 创建、句柄/variant 复制、可变访问和完整结果发布。

`random-samples` 输出 C++ 原始 MT uint32 及五种分布样本；`check_random_samples.py` 使用 NumPy `RandomState` 对照原始 MT，并以 SciPy CDF/KS 和 Poisson 卡方检验验证分布。Poisson 不使用仅适用于连续分布的 `scipy.stats.kstest` 直接判定。

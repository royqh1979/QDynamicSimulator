# 总体架构

## 当前结构

- `zhichangsim`：Qt Widgets 可执行程序，负责 SFD 画布、变量编辑和后续交互。
- `DocumentController` 与 `QUndoStack` 统一处理编辑命令，并通过 ChangeNotification 驱动 Scene 增量同步。
- `qds-core`（别名 `QDS::Core`）：独立于 UI 的核心静态库，承载稳定 ID、变量、连接、图形布局和后续仿真能力；可以使用 QtCore，容器优先采用合适的 Qt 容器。
- `qds-io`（别名 `QDS::IO`）：QtCore I/O 静态库，负责标准 XMILE XML 和 ZIP deflate 容器读写。
- 结果图表使用官方 Qt Charts，仅应用层依赖；Core 与 I/O 不依赖图表模块。
- 应用只能依赖核心库与 I/O 库的公开头文件，核心库不得依赖 Qt Widgets、画布对象或反向依赖应用。

## 后续模块划分

核心库内部按模型结构、方程编译、积分器、运行结果、实验分析和文件互操作划分职责。XMILE/ZIP 读写属于核心或独立 I/O 模块，不得依赖 Widgets。桌面应用后续按画布、方程编辑、元素属性对话框、结果可视化和工作区组织。

M1 先交付 SFD 建模、方程编辑、Euler/RK4、折线图和文件保存，并同步建立计算正确性验证。蒙特卡洛敏感性分析和 Vensim 导入属于后续里程碑，不在初始骨架中预设实现依赖。

## 模块设计索引

- [SFD 查看与编辑器设计](sfd-editor.md)：完整功能清单、连接线/布线子系统和实施计划。
- [SFD 核心模型与画布 Item 架构](sfd-item-architecture.md)：DocumentElement、统一 ID 与命名、Flow/Connector、ChangeSet 撤销、ChangeNotification 同步、生命周期及阀门几何。
- [UI 对象生命周期与指针规则](object-lifetime.md)：Qt 父子所有权、长期 QPointer 引用、Scene/Worker 析构通知及结果数据寿命。
- [应用设置与通用设置对话框](app-settings.md)：图标目录页面注册、Appearance 值对象、QSettings 持久化、字体与图标即时应用及语言重启边界。
- [Vensim、XMILE 与本程序概念对应](vensim-xmile-mapping.md)：元素、Rate、Arrow、Cloud、Comment 的语义和重构边界。
- [Vensim MDL 导入设计](vensim-mdl.md)：记录解析、多方程归并、名称引用转换、Sketch 映射及兼容边界。
- [公式分析器设计](formula-analysis.md)：标量 AST、Pratt Parser、符号解析、依赖图、诊断及分阶段实施。
- [Array 访问与计算设计讨论](array-access-and-computation.md)：布局、句柄、下标/切片/重排、宏与 mapped 参数、归约、状态积分、历史采样及优化边界。
- [仿真引擎设计](simulation.md)：仿真设置、编译与执行顺序、Euler/RK4、运行结果、状态函数边界及正确性验证。
- [状态函数分类与节点设计](stateful-functions.md)：CachedValue、Delay、IntegratedState、ArrayShift、ActiveInitial、DataSeries、QueueState 及独立随机流。
- [Data 与 NA 目标设计](data-and-na.md)：独立 DataVariable、Vensim NA 哨兵、原始/派生 DataSeries、DataPlan 和分阶段实施边界。
- [外部数据与 GET DATA 协议设计](external-data.md)：编译期一次性加载、来源与路径、Data 查询、字符串字面量、DIRECT 文本、DAT 导入及 Plan 复用边界；标量查询、数组 AT/BETWEEN、DIRECT 多维文本和 DAT API 已实现。
- [状态函数依赖审计与静态执行图设计](stateful-dependencies.md)：全状态函数参数/输出审计、统一静态依赖规格、状态输出与输入采样任务及反馈断环边界。
- [内置函数统一实施计划](builtin-function-roadmap.md)：当前能力基线、剩余函数的可实施性/信息阻塞分类、子系统前置条件和统一验收门禁。
- [SIMULTANEOUS 迭代任务组设计](simultaneous.md)：代数环 SCC、组内迭代、初始化/上一 DT 快照、收敛警告及 Euler/RK4 提交边界。
- [FIND ZERO 向量求根设计](find-zero.md)：九参数、末维批次、缩放 Broyden、任务组、method 0/1 和 RK4 工作区边界。
- [线性代数与 Eigen 设计](linear-algebra.md)：固定 Eigen 子模块、Core 私有依赖、矩阵边界、行主序批处理和 INVERT MATRIX 迁移。
- [简单 Vensim 函数协议](simple-vensim-functions.md)：POWER、MODULO、SUPPLY AT PRICE 的纯函数语义、运算符边界及统一验证。
- [NPV / NPVE 离散状态协议](npv.md)：现金流与折现因子的完整 DT 递推、当前输出和分阶段验证。
- [DEPRECIATE 财期折旧设计](depreciation.md)：年龄层资产、schedule 归一化、财期投资归并、边界滚动和完整 DT 提交。
- [INTERNAL RATE OF RETURN 财期现金流设计](internal-rate-of-return.md)：财期归并、NPV 求根、NA、TIME STEP 输出缓存和独立历史。
- [Lookup 模型与求解器设计](lookup.md)：不可变 X–Y 定义、独立/内联 Lookup、插值/外推、编译求值与持久化。
- [分配函数设计](allocation.md)：ALLOCATE BY PRIORITY 的批维映射、优先级分段分配和只读执行协议。
- [纯时间输入函数设计](time-functions.md)：STEP/PULSE/PULSE TRAIN/RAMP、测试输入冻结、数组广播及参考验证。
- [随机函数与 Run 随机流设计](random-functions.md)：RANDOM/NORMAL/LOGNORMAL/POISSON/EXPRND、种子、独立 Stream ID 和 Euler/RK4 取样。
- [ACTIVE INITIAL 设计](active-initial.md)：初始化/运行期公式、分阶段依赖与循环协议边界。
- [N 阶延迟与信息平滑设计](delay-functions.md)：DELAY N/SMOOTH N 及一阶/三阶别名、级联 Level、可变 delayTime 和离散/连续输出。
- [DELAY BATCH 设计](delay-batch.md)：单批次状态、初始在制/backlog、时变参数、实际步事件边界和守恒脉冲。
- [SHIFT IF TRUE 协议与节点设计](shift-if-true.md)：可写 Stock/INTEG 目标、最右维下标、完整 DT 副作用和 COW 边界。
- [统一名称管理与绑定 AST 设计](call-resolution.md)：Document 名称/invokable 索引、只读源 AST 及 Plan 拥有的完整执行 AST。
- [模拟器界面设计](simulation-ui.md)：运行设置、Worker 生命周期、取消、结果 Dock、折线图和数据表。

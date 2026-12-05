# 模拟器界面设计

## 1. 范围与当前基础

状态：运行会话、通用 SettingsDialog 的 Time Bounds 页、Run Name/Enter、Run/Cancel、设置撤销和诊断定位已实现；Run results Dock 已覆盖 Workbench Variable、最新优先 Datasets、加载状态、单变量表格、历史名称和过期提示。Qt Charts 折线图支持多 Run 叠加、Datasets Run 色块、缩放、平移和完整范围复位；Causes Strip 已实现根变量与一级原因的分组曲线、历史原因并集和共享时间轴；Runs Compare 已实现前两个已加载 Run 的数值 Constant 对比。多变量可见性、最近样本提示与结果导出尚未开始。

当前 Core 已提供 SimulationSettings、SimulationPlan、同步 SimulationRunner 和不可变 SimulationRun。本设计覆盖建模到运行的完整工作流、命名结果、Workbench Variable、折线图和数据表。命名多 Run 与叠加比较属于基本结果管理；数组、参数扫描、批量实验和蒙特卡洛仍不提前混入首批实现。

单击建模方式仅作流程参考，不覆盖本项目已经确定的点击放置和点击连线交互。

目标流程：

```text
创建模型 → 编辑结构/方程 → 模型与单位检查 → 命名并运行 → 选择 Workbench Variable → 折线/表格/多 Run 分析
```

界面只调用 Core 公开接口，不在 Widget、Action 或图表中实现公式解析、拓扑排序或积分算法。结果查询统一使用 nameKey，视图不得读取 RunVariableInfo.id；运行副本 EntityId 仅由 SimulationRun 内部用于 nameKey 映射。

## 2. 主窗口组织

### 2.1 Simulation 菜单与工具栏

新增顶层文字菜单 `Simulation`，不设置主菜单图标。菜单和模拟工具栏共享同一批 QAction：

| Action | 默认快捷键 | 作用 |
| --- | --- | --- |
| Run | Ctrl+R | 编译当前 Document 并开始一次新 Run |
| Cancel | Esc，仅运行时捕获 | 请求当前 Worker 取消，不影响编辑器其他 Esc 操作 |
| Graph | — | 在结果区显示 Workbench Variable 的全部已加载 Run 折线 |
| Table | — | 在结果区显示同一变量的逐时刻数据表 |
| Causes Strip | — | 以共享时间轴的分组曲线显示 Workbench Variable 及其直接原因 |
| Runs Compare | — | 比较前两个已加载 Run 的数值 Constant，显示单位、旧值、新值和差值 |
| Simulation settings | — | 打开设置对话框 |
| Export results | — | 导出当前选中变量的 CSV；实现时单独审核文件错误语义 |

- 菜单与工具栏不得分别创建行为对象；图标仍使用极简 SVG。
- Run 在已有运行进行中禁用，Cancel 只在没有运行时禁用。
- 运行实际开始后自动 Lock；Compiling/Running/Cancelling 期间普通编辑禁止，只有数字字面量 Slider 可以为下一次运行修改当前 Document。修改不写入 activeRequest，当前 Worker 继续使用其固定设置，已有结果被标记为旧模型结果。
- 状态栏显示 Ready、Compiling、Running、Completed、Cancelled、Failed，以及当前时间/总进度。

**Run Name**

- 工具栏在 Run 前提供可编辑 `Run name` ComboBox，既能输入新名称，也能从现有命名 Run 中选择；ComboBox 使用 NoInsert，输入尚未运行的名称不会提前占用列表。初始默认使用当前模型中未占用的 Run1、Run2 等名称；运行完成后保留当前名称，不自动递增，只有用户明确修改或选择新名称才创建另一组结果。支持中文，修剪首尾空白，空名称不允许运行。
- 输入框获得焦点时 Enter 与 Run/Ctrl+R 等价；不应要求双击才能编辑。
- 新名称创建新命名结果。选择已有名称并运行时明确询问是否覆盖；取消询问则不启动 Worker，旧结果不变。当前会话暂不提供 Run 删除或改名；后续删除只删除会话数据，改名只改变显示名，均不修改历史结果内容。
- 即使允许覆盖，也只有新 Run 成功完成后才替换同名旧结果；失败或取消不删除已有数据。
- Run Name 是结果身份的一部分，但不是 EntityId，也不进入模型公式命名空间。新建/打开文档时清空结果名称占用。

**Workbench Variable**

- 当前分析变量称为 Workbench Variable，与画布多选集合和图表可见变量集合分开保存。
- 画布单选一个数值 ModelElement 时同步 Workbench 和 Constants 当前变量；无选择、多选、Connector、Cloud、Comment 不改变已有 Workbench，非 Scalar Literal 不改变 Constants 的当前合法项。Graph/Table 和运行成功后的自动打开也沿用当前单选元素。Workbench Variable 的选择不反向同步到画布。Model 面板选择先同步画布单选，再通过同一 `selectionChanged` 边界联动，避免维护两套规则。
- 工具栏/结果区的 Variable Selection 控件提供同一变量列表和搜索；控件与画布选择双向同步。
- 标题栏或紧邻标题的固定区域显示当前 Workbench Variable，修改画布选择、变量改名或文档替换后立即刷新。
- Graph/Table 默认分析 Workbench Variable；若尚未设置则使用首个 Stock，再否则使用首个可输出变量。没有可用结果时提示先运行，不隐式启动新 Run。
- Workbench Variable 只决定当前分析对象；Graph 默认叠加所有已加载 Run。变量下拉框汇总历史 Run 中可用的 Variable，使用公式 AST 排除数值常量，并按 displayName 的本地化顺序排序、以 nameKey 打破并列；后续变量列表仍可加入其他变量。

**模型检查入口**

新增文字 Model 菜单或等价现有菜单位置：Check Model（Ctrl+T）执行结构、公式和可运行性检查；Units Check（Ctrl+U）在单位语义实现后启用。检查结果定位到变量和公式，不能只显示统一失败框。缺少单位检查实现前必须明确标为未提供，不能总报告 Units OK。

### 2.2 设置对话框

Simulation Settings 复用通用 `SettingsDialog` 的图标目录和 OK/Apply/Cancel，由 `SimulationTimeBoundsPage` 和独立的 `SimulationIntegrationPage` 编辑同一个 Document 的 SimulationSettings。Time Bounds 页包含：

- Time unit、Start time、Stop time；
- TIME STEP 与 SAVEPER，不另设 SAVEPER 页面；`Save results every time step` 启用时 SAVEPER 始终等于 TIME STEP 且输入框 disabled，取消启用后恢复可编辑；该布尔与 SAVEPER 数值相等本身分别持久化；

Integration Method 页单独选择 Euler / RK4。两页按 Time Bounds、Integration Method 顺序应用，后一页基于最新 Document 设置构造修改，不覆盖前一页已应用的时间字段。SettingsDialog 在每次 Apply/OK 和页面切换 Apply 时发出应用边界通知，MainWindow 用同一 undo 宏包裹两页写入；首个页面校验失败后不再写入后续页面。
- 时间数值最多保留 6 位小数并去除末尾零；TIME STEP/SAVEPER 的步长为 0.1，Start/Stop 为 1；正数输入下限为 0.000001，与显示精度一致。

Apply 或 OK 时一次性构造不可变 SimulationSettings 并由 DocumentController 提交一个文档级撤销命令；无实际变化时不新增命令。非法组合在页内显示错误，Apply 不关闭且 Document 不变，OK 不得关闭对话框。Cancel 只放弃尚未应用的编辑，不回滚已经 Apply 的命令。TIME STEP 改变时不擅自覆盖用户显式设置的 SAVEPER；若原 SAVEPER 仍等于旧 TIME STEP，可同步为新的 TIME STEP，否则保留并显示校验错误。

模型设置属于 QDS 模型，不属于窗口 QSettings；窗口只记忆对话框几何等纯 UI 状态。通用 SettingsPage 的 apply 返回是否成功，全部页面成功后 OK 才关闭。

### 2.3 结果 Dock

主窗口通过 `setCorner()` 将 BottomLeftCorner 分配给 LeftDockWidgetArea、BottomRightCorner 分配给 RightDockWidgetArea；左右 Dock 占据各自侧边的全部高度，底部 Dock 只占据中间剩余宽度。

新增可隐藏、可停靠的 `Run results` Dock，默认位于底部并参与现有 saveState()/restoreState()。当前最小实现提供 Workbench Variable 与 Run 两个独立选择器、Datasets 勾选列表和单变量时间表；变量搜索、多变量可见性以及 Charts/Data/Diagnostics 三标签整合在后续阶段扩展：

```text
Run results
├─ Datasets：命名 Run、加载状态、最新运行优先
├─ 左：变量搜索、可见性列表、全选/清空、使用画布选择
└─ 右：Charts / Data / Diagnostics 三个标签页
```

- Datasets 同时是 Control Panel 的数据集页面；每个命名 Run 具有独立加载状态。最新运行排在前面，Graph/Table/Causes Strip 默认作用于全部已加载 Run。
- 已加载 Run、Workbench Variable 和图中其他可见变量是三组不同状态，不得共用一个布尔选择字段。
- 默认没有 Run 时 Dock 保持隐藏；恢复窗口布局时以用户保存的可见状态和停靠位置为准，不得在 restoreState 后再次无条件隐藏。关闭窗口时先保存布局，再 reset 仿真会话，避免 reset 的空结果通知改写即将保存的 Dock 可见状态。运行成功且完成时 Document 的 simulationRevision 与该 Run 一致，则自动显示 Graph、选择 lastRunId 对应的此次 Run，并显示 Completed、样本数和 Run Name。运行期间或完成后模型已修改时只保留过期结果，不自动弹出 Dock。即使小模型瞬间完成也遵循同一规则，不让用户靠“是否弹出覆盖提示”判断是否运行。失败/取消运行继续通过状态栏和 Diagnostics 显示，不产生虚假成功图表。
- Diagnostics 复用现有模型检查面板或共享诊断视图，不复制诊断存储。
- 变量列表显示名称、单位、可见勾选状态和 Run 状态，不把名称作为身份。
- 默认显示 Workbench Variable；仅在它为空时选择首个 Stock。Variable/Flow 可搜索并追加，数值常量不进入下拉框；若 Workbench 是被过滤的数值常量，则保留空当前项且不回退到其他变量。文档 reset 先清空 Runs，再发送 Workbench 通知，禁止用旧 Run 回填名称。变量过多时使用列表虚拟化和延迟搜索，不一次生成图表点对象。
- Del/Close 只在结果视图具有焦点时关闭当前输出，不删除数据集，也不删除画布元素。Windows > Close All Output 只关闭输出视图，不清空 Datasets；清空结果需要独立明确操作。

### 2.4 结构、方程与完整性提示

建模到模拟的界面必须显示“结构完成但尚不能运行”的状态，而不是等运行失败后才知道公式缺失。

- 元素创建使用工具栏实体预览；Variable/Stock 点击放置并保持创建工具，Flow/Arrow 通过点击源、移动预览、点击目标完成并支持连续创建。Vensim 的单击起点/终点教程只说明流程，不改变本项目鼠标约定。
- Equation Editor 动作打开当前元素的 FormulaEditorDialog，不新增另一套公式存储。Formula 页保留名称、公式、单位和说明，Simulation range 页维护 Scalar Literal 的 min/max/step；Lock 时两页均只读且不能确认修改。公式编辑器随对话框双向伸缩，不再固定高度。变量列表/补全可以插入名称，候选包括全部内置函数、当前模型 Variable/Flow/Data/Lookup 和自定义宏；Tab/Enter 确认匹配项。换行和空白只影响公式源文本，名称内部不能插入换行。
- 缺少公式、公式不完整、缺少必要输入或存在诊断的元素在画布上有明确警告轮廓/标记；完成后立即清除。颜色不是唯一通道，还需图标或文本以支持可访问性。
- Stock 编辑显示 Initial value 公式、单位和流入/流出关系；Flow 由端点方向自动决定加减。不得把 Stock 初值伪装成可自由编辑的 INTEG 表达式，也不要求用户手工维护净流入字符串。
- Flow/Variable 编辑各自公式和单位；Flow 的方向与符号由 FlowEndpoints 决定，改变方向必须经过现有重连命令。
- Check Model（Ctrl+T）汇总结构、语法、引用、初始化/运行期环和可运行性；错误可定位到元素及公式 SourceSpan。
- Units 输入保留既有单位历史供选择。Units Check（Ctrl+U）需要真正的量纲分析；实现前不提供虚假通过结果。单位错误应指出相关变量、期望/实际单位和运算位置。
- 新建模型可以直接使用默认 SimulationSettings，Time Bounds 设置入口在向导/菜单中清晰可发现；是否强制弹窗由后续可用性测试决定，不强制中断熟悉用户。

## 3. 运行期架构与生命周期

### 3.1 不可变运行请求

UI 不能让 Worker 持有正在编辑的 Document 引用。每次运行创建独立 `SimulationRunRequest`：

```text
SimulationRunRequest（不可变、共享所有权）
├─ shared_ptr<const SimulationPlan>        自包含 ExpandedModel 和绑定 AST
├─ SimulationLiteralValues                 本次 Run 的独立标量 Literal 值表
├─ modelRevision                           源 Document 的 simulationRevision
├─ runName：QString                        本次运行的不可变名称
├─ QVector<RunVariableInfo>                EntityId、当时 displayName、unit
└─ causes                                  源级直接原因映射
```

- 需要完整编译时仍通过 QDS `document.xml` 的内存 XML 读写通道创建独立 Document：DocumentFile 直接序列化为 UTF-8 XML 再在内存解析，不写文件、不经过 ZIP，也不依赖 Scene。命中 compilationRevision 缓存时不再复制或编译，只建立新 Request 和值表。
- 编译完成后，ExpandedModel、LookupDefinition、Dimension、绑定 AST、普通 Literal 及其标量子集和 compilationRevision 全部进入 Plan；源 Document 副本不进入 Request，Worker 不再依赖其寿命。同步和异步 Run 元数据都读取该集合，不再分别解析 source。
- Plan 保存编译修订号，Run 的 modelRevision 继续用于过期判断。RunVariableInfo 完全基于 Plan 的展开变量建立，固定当时的 displayName/nameKey 和单位；历史 Run 不保存原模型对象或双重 ID 映射。若界面需要定位当前模型，只能在相同修订下按 nameKey 做辅助导航。
- 宏在编译期静态展开，Lookup 绑定只指向 Plan 内定义。Request 共享持有 Plan，覆盖 Worker 的整个执行期间及内部绑定图；Plan 不能用于后续已改变编译结构的 Document，纯标量 Literal 数值变化通过新值表输入。
- 副本建立或编译失败时不启动线程，不产生半成品 Run。

### 3.2 Controller 与 Worker

应用侧 `SimulationController` 拥有当前会话：

```text
SimulationController : QObject
├─ shared_ptr<const SimulationRunRequest> activeRequest
├─ SimulationRun 集合                            RunId、runName、shared_ptr<const SimulationRun>
├─ 已加载 RunId 顺序                        最新优先；加载状态独立于结果所有权
├─ Workbench Variable 与可见变量状态
├─ Worker/QThread 的受控生命周期
├─ 原子取消标志
└─ Idle / Compiling / Running / Completed / Cancelled / Failed
```

SimulationRun 发布后不可变；覆盖同名结果也创建新 RunId 和新结果对象，不修改旧 SimulationRun。Worker 和信号只持有 RunId/共享 const 指针，不持有界面对象地址。

- Worker 在独立线程中使用共享 const Request 执行同步 Runner；Core 不依赖 Qt 线程或 Widgets。
- 进度通过带 QObject context 的 queued signal 返回 UI；限制更新频率，不逐公式发送信号。
- 完成后 UI 接收 `shared_ptr<const SimulationRun>`；Worker 不保留可修改结果。
- Cancel 只设置线程安全标志并请求 Runner 协作取消，不强制终止线程。
- 新 Run 必须等待旧 Worker 完全退出；不并行覆盖 activeRequest。
- SimulationController 由 MainWindow/session 直接拥有，DocumentController 只是其 QPointer 弱引用服务，不再兼任 parent。这样 Document 销毁不会连带销毁仍需安全收尾的会话及其外部观察者。
- 新建、打开、替换 Document 或关闭 MainWindow 时先取消并等待 Worker，再清理会话；queued signal 使用 Controller 作为 context，Controller 析构后不得访问窗口。显式 reset 可以通知视图，析构停止则不再发出驱动外部查询的业务信号；内存安全不得依赖 MainWindow 定向 disconnect 或特定兄弟对象销毁顺序。完整规则见 [UI 对象生命周期与指针规则](object-lifetime.md)。
- 不用裸指针捕获 Worker、Controller 或 MainWindow 给长命 lambda。QThread 的 finished 与对象销毁顺序必须专门测试。

首批 UI 不使用“在 UI 线程反复 processEvents”的伪异步方案，避免重入修改 Document 或关闭窗口。

### 3.3 结果文件与文档编辑

QDS 只保存当前 Document，不包含 SimulationRun。当前 Run 只存在于会话，新建/打开文档时清空。后续导出采用 CSV：单 Run 默认使用清理非法文件名字符后的 Run 名加 `.csv`，多 Run 对比使用首个 Run 名加 `-comparison.csv`。若增加 Run 保存/打开，文件只包含 Run 名、时间、变量显示名称/单位和结果序列，不包含模型信息；打开后只作为独立历史数据，不承担重算或模型定位。CSV 导出错误必须明确报告，不以部分文件冒充成功。

### 3.4 结果与文档编辑

多个 Run 用于比较同一模型在不同常量、Stock 初值、公式、结构、积分方法、DT/SAVEPER、Lookup、外部 Data 或随机种子下的结果；输入完全相同时也允许重复运行。每个 Run 都是完整不可变输入及设置产生的历史结果，而不是当前画布的另一块临时状态。

- 当前 Run 是独立历史事实，不进入 Document undo/redo。
- 运行期间只允许通过 Slider 编辑符合条件的数字字面量，为下一次运行做准备；其它普通编辑由 Lock 禁止。Worker 始终使用 activeRequest 的固定 Plan 和值表，不会混入部分新公式或新字面量。
- 修改不修改或删除旧 Run。Completed 与是否对应当前模型是两个维度：模型修订号不同只增加 Outdated，不把 Completed 改为 Failed。
- 首批采用保守失效规则：常量/初值、公式、变量类型、数值对象和 Flow 增删、Flow 端点、数组、宏、Lookup/Data/随机输入、仿真设置以及影响结果解释的名称/单位变化都推进 simulationRevision。
- 元素位置、Route、字体、选择/悬停、画布缩放滚动、窗口布局和不影响计算的 Comment/Connector 展示变化不推进 simulationRevision。undo 后即使内容碰巧恢复，首批也允许保守地保持 Outdated。
- Controller 以 compilationRevision 决定是否需要完整编译，以 simulationRevision 判断历史 Run 是否过期。纯标量 Literal 数值变化只推进后者，后续 Run 复用共享 const Plan 并建立新值表；其它语义变化、Document reset 和设置变化仍重新编译。已有 Run 不隐式重载。
- 运行后的普通模型编辑不修改旧 Run；界面标记 `Results are from an older model`，并提供 Run 按钮刷新。
- 新名称生成新的 SimulationRun，并置于已加载列表首部；相同名称经确认后也只在新 Run 成功时替换旧记录。失败 Run 可以显示自身诊断，任何失败/取消都不得静默删除旧结果。
- SimulationRun 的 RunId 在会话内单调递增；runName 用于显示与覆盖判断，RunId 用于信号、加载列表和界面索引，避免改名或同名覆盖时引用错位。
- 编译副本重新分配 EntityId，因此编译失败信号发出前必须按副本元素的 nameKey 映射回源 Document 的 EntityId；无法映射时归为模型级诊断，不得误指同 ID 的其它源元素。诊断定位只在当前 Document 仍存在该源 EntityId 且用户确认定位当前模型时跳转；历史元素已删除时只显示历史名称，不创建替代对象。

## 4. 折线图与数据表

### 4.1 图表边界

新增 `TimeSeriesChartWidget` 作为 UI 边界，Core 只提供 times 和按 EntityId 的序列。图表实现不得反序列化模型或读取 Document。

首批交互：

- Workbench Variable 及其他选中变量按各自 `(time,value)` 样本叠加，并默认叠加全部已加载 Run；序列名称使用 Run Name，内部用 RunId 区分。各序列不需要插入其他 Run 的采样点，只共享实际时间/数值显示范围；
- 不在每张图中重复显示图例。Datasets 的每个 Run 以实心方格显示对应折线颜色，颜色直接从当前图表序列读取；勾选状态继续控制该 Run 是否加载和参与全部结果视图；
- 缩放、拖动和恢复全范围；
- 光标最近样本提示，显示时间、变量名和值；
- 坐标轴使用实际时间范围与数值范围，不假定等间隔显示文本标签；常量结果应显示为准确的水平线，例如 Population=1000，不能因自动坐标范围显得波动；
- 空选择显示提示，不生成空图片覆盖剪贴板；
- PNG 导出使用离屏渲染，不截取屏幕。

已确定使用官方 Qt Charts，不再引入 QCustomPlot 或维护通用自绘图表框架。Qt Charts 只进入应用层，Core 不依赖它；TimeSeriesChartWidget 继续隔离图表实现。Graph/Table 共用 Simulation 菜单和工具栏 QAction，并切换结果 Dock 的 Chart/Data 标签。当前图表默认叠加全部已加载 Run，不显示图例；滚轮缩放、左键拖动平移，双击同时恢复缩放和平移前的完整坐标范围。Chart 外边距为 2px、内部布局边距为 0，Causes Strip 外边距和图间间距均为 2px，避免标题、图例区域和绘图区之间出现多余空白。10 万样本、10 条序列、连续缩放和 PNG 输出仍作为回归 profile 场景，用于发现异常，不设置当前不需要的极限性能门槛。置信区间带、Causes Strip 等领域图形可在 Qt Charts 基础上组合或少量自绘。

### 4.2 数据表

`SimulationTableModel : QAbstractTableModel` 按需为视图提供数据：

- Data 页在表格上方用独立标题行显示当前 Workbench Variable 的 displayName，与图表标题一致；表格隐藏无业务语义的垂直行号。Data 页显示全部已加载 Run，每个 Run 一列，列名只使用 Run Name；第一列是时间。Run 选择器仅用于当前状态摘要，不限制其他已加载 Run 的数据显示；
- 行使用所有已加载 Run::times 的排序并集，每列通过 EntityId 查询不可变序列；没有该时刻采样的单元格为空，不插值、不强行对齐不同 Run 的时间网格；
- 不复制完整结果矩阵；只构建时间并集，值按各 Run 原始时间下标查询；
- 提供统一有效数字显示，底层 double 不因格式化而改变；
- 支持复制选中区域和后续 CSV 导出；导出失败明确报告，不写部分文件冒充成功。
- 表格必须能滚动到末时刻以核对恒定值或长期趋势；不能只显示首屏就宣称验证完成。

失败或取消的 Run 只展示已完成样本前缀，并在标题中明确状态，不把最后一个点伪装成 stopTime。

### 4.3 原因与 Run 比较（后续分析工具）

- Causes Strip 使用 Workbench Variable 在对应运行副本中的直接原因，显示该变量及 births/deaths 等原因；不能仅凭画面上的 Connector 猜测公式依赖。Variable/Flow 使用 SimulationPlan 在绑定时保存的公式引用（含宏传递依赖），Stock 使用与其端点相连的全部 Flow，不把 Stock 初值公式误当作运行期净流量；运行前不再重复调用 analyzeDocument。
- 运行副本发布 SimulationRun 时同时保存 `EntityId → 直接原因 EntityId`，与 RunVariableInfo 一样不可变。不同历史 Run 的原因集合取并集，根变量固定为第一条，其余按当时 displayName 排序；某 Run 缺少对应原因序列时跳过该 Run，不用当前 Document 补齐或改写历史原因。数值常量原因也显示为水平线，即使它不在普通变量下拉框中。
- `CausesStripWidget` 在结果 Dock 的 Causes 标签中按变量纵向组织独立 `TimeSeriesChartWidget`。每条使用自己的 Y 轴并叠加该变量的全部已加载 Run；X 轴范围、滚轮缩放和拖动平移在各条之间同步，双击任一条恢复全部条带的完整时间范围。Chart/Data/Causes 标签行为相互独立，不修改模型、命名结果、画布选择或加载状态。
- Runs Compare 默认比较加载列表的前两个 Run。较新的 Run 作为新值列，次新的作为旧值列；按 nameKey 对齐数值 Constant，显示变量、单位、旧值、新值和 `new-old` 差值。仅比较 `RunVariableInfo.isLiteral()` 的 Variable，Stock 初值和非数值公式不混入 Constant 表。
- 两侧常量名称取并集并按 displayName 排序，任一侧缺失时对应单元格留空，只有两侧都有序列值时才计算差值。数值格式与现有数据表一致。少于两个已加载 Run 时模型为空，不伪造比较结果；Datasets 的加载变化只重建视图，不修改 Run。
- Lookup 比较在 Lookup 模型实现后加入。这些工具只是分析视图，不修改模型、命名结果或加载状态。

## 5. 错误与边界交互

- 编译错误在 Diagnostics 中显示变量、代码和公式位置；模型检查 Dock 自动显示并在所属 Tab 组中 raise 到前台，点击可定位当前画布元素并聚焦公式编辑器。提示文本不在原因末尾重复 owner 名称，显示时统一补齐句号。
- 非法设置、无公式、未定义变量、代数环、不支持的函数分别显示明确原因。
- 非有限值、时间停滞和 Worker 内部错误终止当前 Run，UI 保持可编辑。
- Cancel 是正常用户操作，不弹错误框；状态栏显示取消时的实际时间。
- 无 Stock 的纯公式模型仍可运行并显示 Variable；数值常量不进入结果变量下拉框。
- 基本数组可以运行，但数组结果 UI 尚未实现，不得把首元素冒充为标量曲线；不支持的 Data、Lookup、随机或状态函数不得显示“运行成功”。

## 6. 测试与 profile

### 6.1 单元和集成测试

使用真实 MainWindow、View 和 Worker 覆盖：

- 菜单/工具栏 QAction 共享、快捷键、启用/禁用和状态栏；
- 设置合法提交、非法保留、Cancel 及 undo/redo；
- 成功、编译失败、运行失败和取消；
- Run Name 默认值、中文名称、Enter 运行、空名称、同名覆盖确认/取消、失败不覆盖旧结果；
- 画布与 Variable Selection 双向同步 Workbench Variable，标题栏刷新，多选不与 Workbench 状态混淆；
- Graph/Table 对 Workbench Variable 和全部已加载 Run 的展示，恒定值水平线及表格末时刻；
- Causes Strip 的空结果、Stock 端点原因、Flow 公式原因、常量原因、历史 Run 原因并集、缺少历史序列、根变量排序、时间轴缩放/复位同步及动态图表可见性；
- Runs Compare 的新旧 Run 表头、数值差、单位、缺失常量空单元格、非 Constant 排除、少于两个已加载 Run 的空表和 Datasets 加载状态切换；
- Datasets 最新优先、加载状态、RunId 稳定性、Close/Close All Output 不删除结果；
- 缺少公式的画布提示、Model Check 定位、Stock 初值/Flow 方向和单位检查未实现时的明确状态；
- 变量选择、图表/表格/诊断切换及结果导出；
- 编辑后结果过期、新建/打开清理、历史名称保持；
- 重复 Run、运行中再次 Run、关闭窗口和替换 Document 的 Worker 取消/等待；
- Controller 销毁后 queued 回调不得访问窗口；
- 首批无界面运行仍是 Core 同步调用，UI 测试与 Core 数值测试分离。

### 6.2 性能

新增独立 UI profile，不把 Worker 调度时间混入 Core 积分 profile：

- 模型副本建立与编译；
- 进度通知频率；
- 变量列表和表格惰性查询；
- 10 万样本/10 序列的图表绘制、缩放与 PNG；
- 大 Run 的结果共享和销毁耗时。

每个 UI 功能阶段继续执行完整单元测试、适用 profile、Release 后 Debug 全量回归和自审。

## 7. 分阶段实施

1. **运行会话基础**：不可变 Document 副本、SimulationController、Worker 生命周期、取消和文档替换保护。
2. **设置与运行入口**：通用 SettingsDialog 的 Time Bounds/Integration Method 页、文档级撤销、Run Name/Enter、Run/Cancel、状态栏和诊断定位。
3. **结果 Dock**：Workbench Variable、命名 Datasets、加载状态、数据表及历史结果过期提示。
4. **Qt Charts 折线图**：统一 TimeSeriesChartWidget 接口，完成 Workbench/多 Run 叠加交互，并用固定场景 profile 检查回归。
5. **结果导出与完善**：CSV/PNG、Close All Output、键盘可访问性、翻译、大结果 profile。
6. **分析工具**：Causes Strip 与数值 Constant 的 Runs Compare 已实现；Lookup 比较、数组结果、参数实验与敏感性分析界面仍分别独立设计。

每阶段单独提交设计所对应的实现和测试；本文件只记录功能设计，不进入 history。


## 8. Lock、Slider 与连续运行

- Lock 是 MainWindow 的编辑会话状态，不进入 Document、QDS、undo 或 Run。用户可手动 Lock/Unlock；模拟实际启动时自动 Lock，Compiling/Running/Cancelling 期间禁止 Unlock，完成、取消或失败后保持 Lock。其它按钮、工具切换和文档操作均不隐式 Unlock。Lock 工具位于 Select 之前；空白画布和元素右键菜单共享同一切换入口，Dock 不再提供重复的 Lock 菜单，运行中的解锁请求仍由 MainWindow 拒绝。
- Lock 禁止普通模型和画布编辑。唯一例外是纯数字字面量 Variable 的 Slider；识别复用模型查询 `Document::isScalarLiteralVariable()`，不把 Slider 资格引入通用 Literal 分类，也不为 Slider 新建变量分类。运行中的 Slider 只影响后续 Run，不修改正在执行的请求或历史结果。
- `SimulationRange{minimum,maximum,step}` 是可选的模型编辑元数据，不进入公式 AST，也不影响结果或编译修订。它只接受 `isScalarLiteralVariable()` 元素，三个数值有限且 min<=max、step>0；当前公式值继续通过 `setScalarLiteralValue()` 写入。范围通过 ElementData/ChangeSet 支持 undo/redo、复制粘贴和 QDS/MDL。Document 只保存和校验 Range，不推导默认值。FormulaEditorDialog 在没有 Range 时按当前 Literal 值提供默认 min/max/step，用户确认后才通过 Controller 写回；取消、只读和未打开公式编辑器均不生成 Range。MDL 仅接受三个有限数值的 `[min,max,step]`，其它范围语法继续发出未保留警告。
- Constants Dock 使用名称/当前值两列表格列出全部 Scalar Literal，名称列按内容分配宽度，数值列 Stretch，选择联动和值编辑均通过 DocumentController。画布在 Lock、单选合法 Literal 且 Document 已保存 SimulationRange 时，于元素下方水平居中显示 Slider；没有 Range 时不显示 Slider，也不由 Slider 推导或保存默认 Range，代理顶边与元素图形底边相距 4px，手柄宽 24px，Slider 下方分别显示最小值、当前值和最大值；解锁、多选、删除或 reset 时隐藏。Scene 不因纯模型更新重设 Slider 代理，Slider 只跟随当前变量的 updated/removed/reset；鼠标按住期间不回写手柄位置。公式编辑器分为 Formula 和 Simulation range 两页，范围在后者编辑，Lock 时所有页只读。所有数值使用去尾随零格式。
- 连续 Run 的结构复用、常量输入和编译/结果修订分离按 [仿真引擎设计](simulation.md) 5.2 执行。字面量公式不进入执行 DAG，Run 开始前直接填写 Arena；但变量身份、Slot、输出顺序和结果元数据不能删除。Lock 不是缓存键，也不应使外部数据或结构变化被忽略。
- 验收覆盖：手动 Lock/Unlock、运行中禁止 Unlock、结束后保持、其它工具不改变状态、Slider 在 Lock/运行中可用、活跃 Run 不被修改，以及第二次 Run 的编译调用次数和新旧常量结果。窗口析构时必须断开 UndoStack 回调，避免 Qt 子对象销毁期间访问已销毁的 MainWindow 成员。

# FIND ZERO 向量求根设计

状态：已实现，双配置全量回归为 29/29；性能见 [FIND ZERO Profile](../profile/find-zero.md)。本文定义九参数 FIND ZERO 的任务组、Broyden 数值内核、跨 DT 初值和 Euler/RK4 边界。矩阵运算遵循 [线性代数与 Eigen 设计](linear-algebra.md)。

## 1. 协议与证据边界

公开 [FIND ZERO](https://www.vensim.com/documentation/fn_find_zero.html) 定义为：

```text
x = FIND ZERO(xs, z, zs, xi, n, skip, tol, max iter, method)
```

- x 是左侧变量，也是求解器的隐藏输入；z 必须由另一个方程给出，并依赖 x。
- 标量和向量均可；多维数组只取最后一维为求解向量，前置维度形成独立批次。
- xs、z、zs、xi 与 x 的元素一一对应；xs/zs 分别缩放 x 和残差 z。
- n 是每批末维参与协议的长度，skip>0 跳过前 skip 个，skip<0 跳过后 -skip 个；skip=0 不跳过。n 以外的元素以及 skipped 元素保持 xi。
- tol>0，max iter 为正整数，method=0 使用 Broyden 搜索；method=1 或其它值每次都重置初始搜索值。
- FIND ZERO 必须定义整个右端，z 必须是普通变量引用；x 到 z 的链内不能嵌套 SIMULTANEOUS/FIND ZERO、随机、外部加载、输出参数或状态副作用。

公开文档没有给出有限差分步长、Jacobian 初始化、线搜索、Broyden 更新细节和逐次中间序列。本实现选择明确的数值协议，只承诺最终残差和解析根一致，不宣称与 Vensim 内部逐次迭代或最大迭代边界完全一致。

## 2. 编译与任务组

新增 `FindZeroNode : BoundCallNode` 和 `FunctionStateKind::FindZero`，不新增源码 FormulaNodeKind。函数签名固定九参数、无输出参数、不可普通内联，所有参数保持 Caller 因果依赖。

```text
MacroExpander / Optimizer（固定 z 引用，禁止内联移除残差变量）
  ↓
Binder
  ├─ 校验整个右端、owner、残差引用和配置依赖
  └─ FindZeroNode：owner 残差 EntityId、组下标
  ↓
DependencyAnalyzer
  ↓
Scheduler：现有 SCC 同时识别 SIMULTANEOUS / FIND ZERO
  ├─ 一个 SCC 至多一个 FIND ZERO owner
  ├─ FIND ZERO 与 SIMULTANEOUS 不得同组
  ├─ 组内只允许可重复求值的纯代数任务
  └─ 断开指向 owner 的反馈边，固定其余任务拓扑
  ↓
FindZeroGroupPlan
  ├─ owner / ownerSlot / residualSlot
  ├─ initializationTasks / evaluationTasks
  └─ 固定数组成员 StateSlot
```

每次残差求值先把候选 x 写入当前 ValueArena，再执行组内普通任务；owner 的 FindZeroNode 本身不在残差任务中执行。z 必须属于同一 SCC，xs、zs、xi 和控制参数必须来自组外，避免配置在迭代中变化。

无 FIND ZERO 的普通代数环保持原诊断。多个独立组可共存；宏先展开再建组。显式元素方程、Stock owner、不完整数组方程和组内嵌套求解明确拒绝。

## 3. 数组和参数校验

owner 的最后一维长度为 `lastSize`，标量视为长度 1；批次数为总元素数/lastSize。n 必须满足 `1<=n<=lastSize`，`abs(skip)<n` 且至少留下一个活动元素。所有批次使用相同 n/skip/tol/max iter/method。

xs、zs、xi 和 z 必须与 owner 具有完全相同的 dimensions/shape；标量 owner 接受标量。首版不按名称重排这些协议向量，也不把标量广播到整个向量。所有控制参数必须为有限标量，n、skip、max iter 必须为整数；xs/zs 必须有限且非零，xi 和残差必须有限且不是 NA。

## 4. 缩放 Broyden 数值内核

对每个批次定义：

```text
u = xs .* x
f = zs .* z
```

只需求解活动元素，非活动元素固定为 xi。残差收敛使用：

```text
max(abs(f[i])) <= tol
```

初始 Jacobian 在缩放点 u 上使用一阶向前有限差分：

```text
h[j] = sqrt(machineEpsilon) * max(1, abs(u[j]))
J[:,j] = (f(u + h[j]*e[j]) - f(u)) / h[j]
```

Eigen `FullPivLU` 检查初始 Jacobian 可逆性并求逆，得到 H≈J^-1。每轮计算 `s=-H*f`，再用最多 12 次二分回溯寻找残差无穷范数不增的步长。接受 `uNew=u+alpha*s` 后执行 good Broyden 秩一更新：

```text
y = fNew - f
H += ((s - H*y) * (s^T*H)) / (s^T*H*y)
```

分母非有限或过小时跳过该次秩一更新；后续无法降低残差或逆 Jacobian 非有限时，重新建立有限差分 Jacobian。无法降低残差、Jacobian 奇异、非有限值或达到 max iter 均为 `find-zero-not-converged`/相应数值错误，Run Failed；普通公式错误和取消保持原通道。每次残差求值检查取消。

所有 Eigen 矩阵和向量只是当前求解批次的私有工作区。初始 x、xs/zs/xi 和输出仍使用项目 ArrayValue/QVector；不引入 Eigen Tensor 作为模型数组。

## 5. 初始化、method 与 RK4

每个 Run 和组拥有独立 `FindZeroRunState`：

```text
previousSolution   最近完整 DT 的接受解
previousTime       RK4 当前 DT 开始时的 previousSolution 快照
numericWork        不复用为跨 DT Jacobian，仅复用存储
```

- 初始化总是从 xi 开始，成功后保存 previousSolution。
- method=0：后续完整 DT 从 previousSolution 开始；method=1 及其它值：每次从 xi 开始。
- 非活动元素每次均重置为 xi。
- RK4 在当前点求解前保存 previousTime；三个中间阶段从 previousTime 开始，不继承当前点或其它中间阶段的解。
- 中间阶段不更新 previousSolution；只有初始化和每个 DT 当前点的成功求解更新它。
- 不跨 DT 复用 Jacobian 或逆 Jacobian，避免 RK 中间阶段污染接受状态；数值工作区不进入历史 Run 或共享 Plan。

## 6. 正确性验证

至少覆盖：

1. 标量线性根、标量非线性根和公开平方残差示例。
2. 三维市场出清示例，所有价格为 50；前置维度的多个独立批次。
3. n 子集、正/负 skip、非活动元素保持 xi。
4. method 0/1 在时变目标下结果一致，并用残差求值次数证明 method 0 能利用上一 DT 解。
5. 初始化、Euler/RK4、短末步、多个 Run 隔离和 previousTime 恢复次数。
6. 不收敛、奇异 Jacobian、非法 n/skip/tol/max iter、布局不匹配、非有限/NA 和取消。
7. 非根部、z 非引用、多个 owner、Stock、显式元素、嵌套 SIMULTANEOUS、随机/状态/外部/输出参数拒绝。
8. MDL 文本导入到运行的端到端示例，以及宏展开实例。

参考使用可解析方程或独立数值结果，不伪造官方输出文件或 PySD 支持。

## 7. Profile 与完成门禁

独立 `profile-find-zero` 固定标量、三维向量和批量模型，分别测量编译和 Run，记录求解次数、Broyden 迭代、残差求值、有限差分列求值、previousTime 恢复、失败数和 checksum。与普通无环模型及 method 0/1 对照，不只记录总耗时。

完成后执行专项测试、Release profile、Release 后 Debug 全量回归和自我审核，再停止等待评审。未经当前功能批准不提交、合并、推送或开始其它功能。

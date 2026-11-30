# ValueArena 统一变量存储实验

创建时间：2026-11-30 08:19:54 +0800

分支：`experiment/value-arena`，基于 `master` 的 `5ec5ddf`。这是测量实验，不是已批准的正式迁移，不提交、合并或推送。

## 1. 目的

检验全局阶段值与宏局部值共用连续 Value 存储后，对现有无局部变量宏和普通函数是否有明显影响。实验结果用于决定多公式宏的局部变量/输出别名设计，不以理论结构代替测量。

## 2. 实验结构

```text
ValueArena 原始连续存储
├─ 当前全局区：variableCount 个 Value
├─ 下一 DT 全局区：variableCount 个 Value
├─ RK4 临时阶段全局区：variableCount 个 Value
└─ 宏调用区：固定数量的 Value slot，按 SP 建立/恢复帧
```

- 全局区只在 Plan 变量数确定后分配精确空间；三个区域 slot 布局一致。
- 宏调用区使用可配置的局部 Value 数量上限，实际字节数由容量和 `sizeof(Value)` 计算；实验先用集中命名的默认常量，未来可接入配置，不在文档中写死数值。
- 存储不使用 QVector。所有 Value 通过绝对 slot/区域 base+slot 直接访问；宏帧仍使用 frame base+local slot。
- 输出目标可解析为同一存储中的 ValueSlot，不需要指针别名或输出复制；本实验先保持现有输出语义用于回归，不在结果未明前完成多公式宏。
- 当前/下一/RK4 阶段复制只复制全局 Value 区域，不复制宏帧。历史序列仍是独立的 slot 对齐容器，不放入 Arena。
- 运行期没有全局或局部名称查询，也没有 EntityId→Value 哈希查询。

## 3. 对象职责与实现边界

ValueArena 和 ExecutionStack 是不同对象，不得改名或合并：

```text
EvaluationContext（拥有二者，保证 Arena 比 Stack 长寿）
├─ ValueArena
│  ├─ 实际原始 Value 存储：全局区域 + 宏内部变量区域
│  ├─ valueSP：下一个待分配的局部 Value 位置
│  ├─ 构造/析构局部 Value、恢复 valueSP
│  └─ value(slot)：直接访问实际 Value
└─ ExecutionStack（非拥有 Arena 引用）
   ├─ StackEntry = Value 或 ValueSlot
   │  ├─ Value：直接保存标量输入；数组只保存 ArrayValue 句柄
   │  └─ ValueSlot：局部变量或实际输出目标在 Arena 的位置
   ├─ entrySP：StackEntry 栈顶
   └─ Frame 数组 + frameCount、caller base / entry base
```

内部变量先在 Arena 的 valueSP 处构造 Value，再将其 ValueSlot 压入 ExecutionStack。正式多公式宏的输出参数只压入实际目标 slot，不分配或修改 Value；全局目标使用 stageBase+globalSlot，caller 局部目标直接沿用其 ValueSlot。只有实际公式读写时才通过 slot 访问 Arena，不需要退出时输出复制或另一条输出引用栈。本实验尚未迁移现有宏输出执行，现有输出仍由原 OutputReferenceStack 完成；StackEntry 的直接值/slot 行为由独立单元测试验证。

ExecutionStack 只有一个 entrySP；frameCount 是帧数组计数，不再引入 frameSP。调用 Mark 保存 entrySP、valueSP 和 frameCount，退出分别恢复。直接输入 Value 不进入 Arena，压入 slot 不读取、不复制、不修改目标 Value。

Runner 用区域 base 表示 VariableState，阶段赋值显式复制全局 slot。通用无 Plan 求值只配置局部 Value 区，行为不变。

本实验必须保持：

- 数值、checksum、采样时点和 Euler/RK4 阶段结果；
- 数组 ArrayValue 句柄及历史不可变性；
- 输出参数、DELAYP、Stock/Flow、显式积分、CachedValue 和随机状态；
- 取消、失败前缀、Plan 移动和通用求值；
- 局部 Value slot 容量上限及溢出错误。

## 4. 基线与测量

基线程序在修改前复制到 `/r/value-arena-baseline/`，源码身份为 `5ec5ddf`；该目录在实验结束后删除。两边均使用同一 Release 构建配置、Qt 5.15.18/GCC 8.1.0 和当前机器。

```text
profile-simulation 1000
profile-output-parameters 1000 1000
```

重点比较：

- 无输出宏 Euler/RK4；
- 普通时间函数、Lookup 和纯代数分解场景；
- Stock Euler/RK4、数组、DELAYP 和带输出宏，检查是否把成本转移到阶段复制；
- 编译/运行总耗时、每步/求值耗时、checksum、分配次数和累计分配字节。

基线与候选至少三轮交替运行。若候选稳定回退，记录实际开销并撤回，不通过修改场景或选择性平均掩盖。

## 5. 验收与停止点

先运行核心仿真/求值和 I/O 参考测试，再执行 Release 后 Debug 全量。记录所有原始轮次、异常和最终结论。若结构或性能不适合，标记 `-abandon`；只有用户明确批准后才进入正式宏重构或提交。

## 6. 首轮实现与复制修正

首轮候选通过核心仿真 36 项、求值 31 项和 I/O 参考 25 项。额外直接测试 StackEntry 的 ValueSlot 别名：压入 slot 本身不复制值，经 Stack 写入后 Arena 目标改变，恢复后 valueSP 归零。

首轮交替测量中，无输出宏 Euler 基线三轮为 269.963、277.026、281.095 ns/步，候选为 271.388、284.269、277.711 ns/步，均值约 +0.6%，没有明显回退；但 Lookup 和时间输入分别出现约 8.8% 和 5.2% 的回退。

原因是 QVector 基线在没有 Stock/显式 INTEG 的纯代数 DT 中通过 COW/移动复用当前值，而候选仍逐步调用 copyGlobals。候选已改为只有 Stock 或显式 INTEG 需要提交新全局状态时才复制当前/下一区域；纯代数模型直接复用当前区。该布尔在 Run 开始时计算一次，不逐步扫描 IntegratedStatePlan。修正后的完整三轮另记，不删除首轮回退数据。

## 7. 修正后对照结果

修正后核心仿真 36 项、求值 31 项再次通过。以下为三轮均值；输出参数工具使用 ns/步，其余为总 ms。

| 场景 | 基线均值 | ValueArena 均值 | 变化 |
| --- | ---: | ---: | ---: |
| 无输出宏 Euler | 276.964 ns | 272.778 ns | -1.5% |
| 带输出宏 Euler | 307.032 ns | 304.884 ns | -0.7% |
| DELAYP Euler | 479.875 ns | 475.632 ns | -0.9% |
| 宏求解 | 215.436 ms | 214.599 ms | -0.4% |
| 时间输入 | 465.986 ms | 469.922 ms | +0.8% |
| Lookup | 155.502 ms | 161.703 ms | +4.0% |
| Stock Euler | 248.762 ms | 220.902 ms | -11.2% |
| Stock RK4 | 774.860 ms | 624.193 ms | -19.4% |
| 数组 Euler | 5913.007 ms | 5876.537 ms | -0.6% |

结论限定为：统一 ValueArena/StackEntry 对无输出宏没有明显性能回退，主宏和时间函数接近基线；Lookup 存在约 4% 的残余回退，不能声称所有普通函数完全无影响。Stock/RK4 有进一步收益。候选保留给设计审核，不据此自动合并。

Release 与 Debug 均构建 `all-test-targets all-profile-targets`，CTest 各 17/17 通过。实验仅完成 Arena/StackEntry 结构和无局部路径验证，尚未迁移宏输出到 ValueSlot，也没有实现多公式局部方程；这些必须由后续评审决定。

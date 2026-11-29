# ExecutionStack 固定存储重构计划

创建时间：2026-11-29 10:24:51 +0800

分支：`perf/execution-stack-fixed-storage`。本阶段允许实现与测试，不自动提交、合并或推送；复用标准 Release/Debug 构建目录。

## 问题与目标

ExecutionStack 使用 QVector<Value>/QVector<Frame>，恢复 SP 需要通用 resize、共享状态检查和 variant 析构。数组分支扩大 mappedFunction 后，Guard 内联和生成代码发生回退。既有设计已经明确每个 Run 使用固定 4 MiB 逻辑调用栈，因此不需要 QVector 的扩容和写时复制能力。

目标：

- 固定连续存储 + SP，压栈时显式容量检查，恢复时析构尾部值并恢复 SP；
- 不改变 Value、ArrayValue、宏参数、局部帧和错误语义；
- ExecutionStack 明确禁止复制；EvaluationContext 禁止复制构造和 operator=，通过显式 derive() 从现有配置创建独立 Context，新 ExecutionStack 为空，不复制或共享活跃栈；
- 首次实际需要压栈时分配固定块，避免无栈公式承担分配；
- 保持数组 Canonical 布局、随机序列和全部历史结果不变。

## 非目标

- 不改 union/variant 表示，不引入自定义智能指针；
- 不拆分 mappedFunction，不改随机分布、宏签名或求值顺序；
- 不改变固定容量语义之外的公共 API，不顺带优化其它热点。

## 步骤与验收

1. 以已完成的微基准和 profile-simulation 为基线，记录 stack_restore_two、STEP、RANDOM 和完整执行步骤。
2. 将 QVector 存储迁移为固定连续存储和 SP；pushValue/pushFrame 返回容量检查结果，调用点生成明确求值错误。
3. 审核 EvaluationContext 复制点，实现配置复制、栈新建；保持 Guard 的 RAII 恢复语义。
4. 增加固定容量溢出、恢复后复用、宏帧溢出、ArrayData 生命周期和错误路径测试。
5. 对比微基准和完整 profile，执行 Release 后 Debug 全量测试，更新设计、NEWS、history 和 profile，停止等待审核。

不得通过删除容量边界、跳过错误场景或改变随机序列来制造收益。若固定初始化或容量检查造成回退，保留数据并重新评估。

## 实施与首轮结果

1. ExecutionStack 改为固定连续 Value 存储和 SP，首次压栈分配 4 MiB；pushValue/pushFrame 返回容量检查结果，mappedFunction/invokeMacro 生成明确错误。restore 析构尾部 Value 并恢复 SP，不再调用 QVector resize。
2. ExecutionStack 禁止复制、允许所有权移动；EvaluationContext 禁止复制构造和 operator=，derive() 显式创建独立配置和全新空栈，reader/时间/scope/状态指针保留，随机流只继承默认种子。TestMacros 的复制点已改用 derive()。
3. 新增固定容量溢出、恢复后复用、宏帧上限、ArrayValue 写时复制和 derive 独立栈测试；TestEvaluation、TestMacros、TestSimulation 专项均通过。
4. 三轮微基准：两个参数入栈/恢复 -22.29%，STEP -5.92%，RANDOM -6.93%；空栈恢复 +66.69%（绝对约 2 ns）。仅初始化 +0.98%，组合随机 +1.45%。
5. 完整场景：普通 Euler -6.92%、RK4 -1.48%、数组 Euler -19.13%、Lookup 求解 -11.77%、宏求解 -3.72%；时间输入 +0.31%，随机函数 +2.87%。收益与残余差异均保留，详见 [ExecutionStack 固定存储 Profile](../profile/execution-stack.md)。

Release 的 all-test-targets/all-profile-targets 构建及 CTest 18/18 通过，Debug 的 all-test-targets 构建及 CTest 18/18 通过；`git diff --check` 通过。容量单位使用 bytesPerMebibyte/runValueStorageMebibytes 命名，分配与 valueCapacity 统一派生。按用户批准提交，不合并、不推送。

## 随机场景追加验证

追加五轮后，完整随机函数 master/固定栈均值为 1549.706/1571.062 ms（+1.38%）；八轮合计为 1551.264/1581.359 ms（+1.94%）。追加轮次直接 RANDOM -2.79%、仅初始化 -1.88%、组合场景 +1.37%。早期约 8% 的回退未稳定复现，随机组合场景最终评价为接近基线但仍有小幅波动，未选择性删除早期回退轮次。

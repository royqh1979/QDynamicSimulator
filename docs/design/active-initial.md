# ACTIVE INITIAL 设计

## 协议

`ACTIVE INITIAL(active eq, initial eq)` 必须独占整个右端公式。初始化阶段只求值 `initial eq`，运行阶段只求值 `active eq`。初始表达式用于计算 Stock 等状态的初始条件，不是运行期缓存值，因此复用现有 BuiltinCallNode，不增加 CachedValue 状态槽或新 NodeType。

初始化依赖图只包含 initial eq 的引用，运行期依赖图只包含 active eq 的引用。每个参数编译后恢复外层 DependencyPhase，避免嵌套调用把 RuntimeOnly/InitializationOnly 重置为 Both。

`inlineSafe=false`，因为结果取决于执行阶段。Analysis、Compiler、Evaluator 共用签名；MDL 多词名称在导入边界转换为 `active_initial`。

函数名匹配要求后续非空白字符为 `(`，防止把 `active initial variable` 等以函数名开头的变量错误截断。MDL 转换诊断同时保留转换后的公式，便于定位解析问题。

## 边界

ACTIVE INITIAL 只断开其初始化表达式允许的初始化环，自身不负责运行期历史反馈。当前实现仍按 `unsupported-runtime-scheduling` 拒绝 active eq 与 Delay/SMOOTH 的反馈；复审已确认该拒绝会漏掉可静态调度的合法模型，不能以“同一 DT 重算 active”为理由保留。目标是由通用状态依赖协议拆分状态输出与输入采样，而不是为 ACTIVE INITIAL 增加重算特判。完整审计和目标设计见 [状态函数依赖审计与静态执行图设计](stateful-dependencies.md)，迁移边界见 [仿真依赖阶段与状态反馈重构计划](../history/2026-12-02-simulation-dependency-phases.md)。

## 验证

- 普通 Stock 初始化、Euler/RK4 运行序列；
- 数组、宏展开、非法嵌套与参数个数；
- SDXorg `active_initial` 的 Vensim/PySD 输出；
- 运行期读取次数和 Release profile。

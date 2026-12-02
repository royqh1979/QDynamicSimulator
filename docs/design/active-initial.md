# ACTIVE INITIAL 设计

## 协议

`ACTIVE INITIAL(active eq, initial eq)` 必须独占整个右端公式。初始化阶段只求值 `initial eq`，运行阶段只求值 `active eq`。初始表达式用于计算 Stock 等状态的初始条件，不是运行期缓存值，因此复用现有 BuiltinCallNode，不增加 CachedValue 状态槽或新 NodeType。

初始化依赖图只包含 initial eq 的引用，运行期依赖图只包含 active eq 的引用。DependencyAnalyzer 使用统一 FunctionDependencySpec 保留外层调用阶段，避免嵌套调用把运行期参数重置为初始化参数。

`inlineSafe=false`，因为结果取决于执行阶段。Analysis、Compiler、Evaluator 共用签名；MDL 多词名称在导入边界转换为 `active_initial`。

函数名匹配要求后续非空白字符为 `(`，防止把 `active initial variable` 等以函数名开头的变量错误截断。MDL 转换诊断同时保留转换后的公式，便于定位解析问题。

## 边界

ACTIVE INITIAL 只断开其初始化表达式允许的初始化环，自身不负责运行期历史反馈。运行期由统一状态依赖协议拆分 Delay 状态输出与输入采样，ACTIVE INITIAL + SMOOTH 等合法反馈使用编译期固定任务顺序，不需要 DT 内重算 ACTIVE INITIAL；真实当前代数环仍被拒绝。完整协议见 [状态函数依赖审计与静态执行图设计](stateful-dependencies.md)。

## 验证

- 普通 Stock 初始化、Euler/RK4 运行序列；
- 数组、宏展开、非法嵌套与参数个数；
- SDXorg `active_initial` 的 Vensim/PySD 输出；
- 运行期读取次数和 Release profile。

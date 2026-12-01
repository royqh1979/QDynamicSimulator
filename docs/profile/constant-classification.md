# Constant Literal 源 AST 分类 Profile

## 范围与方法

本次只把用户原始普通 Variable 的数字字面量分类移到源 AST，并让 Plan/Run 共享分类结果；不包含常量求值、DAG 推导或运行期调度优化。同步/异步入口不再各自解析 source，MacroExpander 不再为输出目标复制生产者 source。

使用 Windows、GCC 8.1.0、Qt 5.15.18 静态 Release，直接运行：

```bash
profile-formula.exe 1000
profile-simulation.exe 1000
```

公式基线来自同一工作负载修改前的 `constant_formula_classification`：1000 次总计 0.8409 ms，每次 0.8409 μs，包含重新解析源文本。候选 `numeric_literal_ast_classification` 直接读取已有 AST。

## 结果

| 操作 | 基线 | 候选 1 | 候选 2 |
| --- | ---: | ---: | ---: |
| 数字字面量 AST 分类，1000 次总耗时 | 0.8409 ms | 0.0275 ms | 0.0162 ms |
| 每次分类 | 0.8409 μs | 0.0275 μs | 0.0162 μs |

绝对收益很小，但确认消除了重复文本解析，目的主要是职责和一致性，不把它作为积分性能优化。

`profile-simulation` 的原始输出 checksum 均保持不变。候选第一轮普通 Euler/RK4、宏、随机与数组结果完成且 checksum 不变。后续一轮出现明显系统负载：未修改的数组 Euler 从约 2.2 s 变为 8.75 s，Lookup、时间和随机负载也同步大幅上升；该轮不用于收益或回退结论。公式第二轮的 `document_analysis` 同样由约 3–4 ms 异常升至 31.38 ms，不纳入分类之外的分析结论。

功能测试覆盖源数字字面量、正负号、表达式、引用、无效公式、Stock/未知 ID、宏主返回/输出目标、全部生成变量及 Run 元数据一致性。NOISE SEED 的合法输入集合不变。

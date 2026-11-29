# INITIAL 功能与执行路径性能审查（已完成）

创建时间：2026-11-29 08:37:03 +0800

分支：`feature/initial-function`，基于已完成 XIDZ/ZIDZ 的 `feature/safe-division`。本功能允许提交，不允许合并或推送。

## 目标与不变量

实现 Vensim INITIAL 和 XMILE INIT，并以 PySD 同模型逐时刻结果验证。初始化阶段必须计算全部 INITIAL，包括被条件短路的节点；运行期和 RK4 阶段只读取常量结果。Document/Plan AST 不可变，普通变量不增加初始值/当前值双份缓存，Delay 数值、checksum、运行期分配和错误行为不得改变。

固定负载、工具、全部原始数值和命令见 [内置函数验证与 Profile](../profile/builtin-functions.md)。基线使用本分支修改前已构建的 Release 可执行文件，最终复用同一 Release 构建目录；没有新建一次性构建目录。

## 基线

- `profile-builtins 1000000 16`：safe_division_scalar 1355.153 ns/轮，safe_division_array 3807.209 ns/轮，checksum 分别为 11、248。
- `profile-simulation 1000`：Euler 357.402 ms，RK4 1293.210 ms，数组 Euler 7746.880 ms。
- `profile-delay 100 1000 16`：Material 数组 286.756 ns/element-step，Information 数组 232.724 ns/element-step。

## 实际过程与设计修正

1. 以 PySD 3.14.2 生成 INITIAL 参考，确认普通及派生 INITIAL 在 STEP 后保持初值。增加条件分支后确认：初始化时未进入分支、TIME=1 才启用的 INITIAL 仍返回初始输入 -1，而不是运行期输入 4。
2. 最初采用初始化期完整 AST 预扫描。旧场景复测后确认它会让无 INITIAL 模型也承担额外遍历，取消该方案。
3. 改为编译期记录 INITIAL 节点。中间方案把补初始化检查放入每个变量和数组元素的公共求值循环，多轮 Delay 数组场景出现约 5–7% 回退；该职责划分和热路径检查被撤回。
4. 中间方案还曾在 BoundCallNode 增加 INITIAL 类型，使 Delay 入口增加分支，并让 INITIAL 缓存读取检查无关 Delay 状态指针。最终改为独立 InitialNode，只访问自己的结果槽。
5. 最终调度为：正常初始化经过的 InitialNode 立即计算；首轮变量初始化结束后、运行期开始前，按编译列表补算条件短路节点。普通变量和数组运行循环不包含 INITIAL 检查，也不进行 AST 替换。
6. 增加标量、Apply-to-All、显式数组元素、数组条件短路、随机初值、INIT 别名、Euler/RK4、错误及带状态宏测试。Profile 通过 input_reads 证明计时期间参数读取次数不再增长。

## 最终结果与异常保留

- INITIAL 标量缓存读取 5.858 ns/轮；16 元素每轮 83.136 ns，4 元素每轮 23.132 ns。
- 参数读取总数分别固定为 1、16、16（4 元素为 4），百万轮运行后不增长。
- safe_division_scalar 最终 1269.875 ns/轮，safe_division_array 3645.344 ns/轮，checksum 不变。
- 普通仿真最终 Euler 381.309 ms、RK4 1328.910 ms、数组 Euler 7897.370 ms。
- Delay 最终 Material 数组 300.053 ns/element-step、Information 数组 246.077 ns/element-step；checksum 和运行期分配不变。
- 多轮旧场景仍保留约 2–6% 计时差异。点计数和分配数据没有显示新的运行期重复求值、AST 遍历或分配，不能把剩余差异全部归因于某项新增指令；不选择性删除回退轮次，也不继续无证据调整算法。
- 每 100 次编译的对象存储统计约增加 1600 字节，来自 CompiledFormula 的 INITIAL 指针列表对象；编译分配次数和全部运行期分配不变。

## 验证与收尾

- PySD 同模型参考测试 `io-simulation-results initialFunctionModel` 通过。
- Release `all-test-targets`、`all-profile-targets` 构建成功，CTest 18/18 通过。
- Debug `all-test-targets` 构建成功，CTest 18/18 通过。
- `git diff --check` 通过；PySD 生成的中间 Python 模型和缓存不纳入提交。
- 最终提交仅限 INITIAL 功能、测试、参考、文档和 profile；不合并、不推送，标准 Release/Debug 构建目录保留。

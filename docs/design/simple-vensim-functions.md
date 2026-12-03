# 简单 Vensim 函数协议

## 1. 范围与依据

实现 Vensim `POWER(BASE,X)`、`MODULO(A,B)` 与 `SUPPLY_AT_PRICE(q,pp,price)` 的标量、数组、宏和仿真求值；后续增加 `LOG(X,Y)` 任意底对数。依据为公开的 [POWER](https://www.vensim.com/documentation/fn_power.html)、[MODULO](https://www.vensim.com/documentation/fn_modulo.html)、[SUPPLY AT PRICE](https://www.vensim.com/documentation/fn_supply_at_price.html)、[LOG](https://www.vensim.com/documentation/fn_log.html) 文档，以及 SDXorg 固定快照中的 `tests/power`、`tests/rounding`、`tests/subscripted_round` 参考输出。`POWER` 在 PLE 中要求使用 `^`，因此函数和运算符必须具有相同语义。其它未实现项均涉及状态、外部 Data/NA、交互、求解器或专用协议，不属于本纯函数批次。

## 2. POWER 与 ^ 的唯一实现

官方协议要求：

- 整数指数直接计算；
- 非整数指数按 `EXP(X * LN(BASE))` 计算；
- `POWER(BASE,X)` 与 `BASE^X` 相同。

现有 `BinaryOperator::Power` 不得继续单独使用 `std::pow` 形成另一套语义。新增 `vensimPower()` 普通函数同时供 `POWER` 和 `^` 调用；整数路径可使用 `std::pow`，非整数路径使用 `std::exp(exponent * std::log(base))`，不处理成自定义实数幂或静默替换非法输入。

## 3. MODULO 与现有 % 的边界

`MODULO(A,B)` 按 `A - QUANTUM(A,B)` 计算。与当前 QUANTUM 一致，B 不大于 0 时 QUANTUM 返回 A，因此 MODULO 返回 0；B 大于 0 时使用截断除法，余数符号与被除数一致。

现有 `%` 已实现“结果与除数同号”的规则，并有独立单元测试，不能为复用其实现而改变。`MODULO` 使用独立 `vensimModulo()`，不修改 `%` 的既有行为。

两者均为无状态纯函数，`FunctionSignature` 设置 `simulationSupported` 和 `inlineSafe`，复用 `BuiltinCallNode`、普通 `elementwise` 广播及错误传播，不新增节点类型或运行期状态。

## 4. SUPPLY AT PRICE

- 类型 0 返回固定 q；类型 1–4 返回 `q - profileAllocation(q, profile, price)`，与 DEMAND AT PRICE 的下降 profile 互补。
- 类型 5 使用官方正向弹性：`price < pwidth` 时 `q * (price/ppriority)^pextra`，否则 `q * (pwidth/ppriority)^pextra`；`pextra <= 0` 与 DEMAND 一样退化为固定 q。
- 复用 DEMAND AT PRICE 的批量维度绑定和四值 profile 校验，不为供给再写一套广播逻辑。PySD 没有 SUPPLY AT PRICE，正确性以官方 Appendix E 公式、profile 互补关系和边界断言验证。

## 5. 验证

- 标量正常值、整数/非整数指数、负底数、负指数及 `POWER` 与 `^` 一致性。
- MODULO 正负被除数、非整数、B=0、B<0，并确认 `%` 原有用例不变。
- 数组广播、维序、宏展开、Euler/RK4 和 QDS 往返。
- 使用 SDXorg Vensim `output.tab` 做全变量/时刻一致性验证，不用 np.power 或 Python `%` 冒充 Vensim 协议。
- `profile-builtins` 记录 POWER 非整数指数和 MODULO 的耗时、checksum、每次参数读取次数，确认每个参数只求值一次。
- 同场景 `profile-integrated-state 100 1000 16` 对照基础标量/数组 INTEG；出现超过 3% 回退必须停止，不提交。
- 完成 Release 后 Debug 的 `all-test-targets` 和完整 CTest。

## 6. LOG(X,Y)

`LOG(X,Y)` 返回以 Y 为底的 X 对数，使用 `LN(X)/LN(Y)`。X 必须大于 0，Y 必须大于 0 且不等于 1；非法定义域产生普通非有限求值结果，仿真按既有非有限值通道失败，不替换为 0 或 NA。

函数签名允许一到两个参数，原单参数 LOG 继续表示自然对数，LN 和 LOG10 不变。二参数形式复用现有二元 elementwise 广播，标量/数组共用同一数值函数，不新增节点或状态。LOG(POWER(A,Y),A) 与 Y 的一致性、官方 LOG(4,2)=2 和 LOG(4,16)=0.5 作为黄金断言；非法真数、底数 0/1/负数和数组错误路径必须保留。

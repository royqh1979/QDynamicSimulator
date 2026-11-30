# IntegratedState 验证与 Profile

## 正确性验证

- INTEG：常量/线性速率、INTEGR 别名、Euler/RK4、解析解、数组、反馈断环、非法 placement 和运行期 Causes 依赖。
- FORCST：FORECAST/FORCST 别名、初始 AV=input、内部平均状态、零分母和数组。
- TREND：初始趋势、ABS(AV) 分母、数组、非法 arity 和非有限状态失败。
- `tests/data/integrated-state.mdl` 由 `tests/reference/generate_integrated_state.py` 使用 PySD 生成逐时刻参考，INTEG/FORCST 全序列通过。
- SDXorg `trend` 和 `subscripted_trend` 的 Vensim 输出通过。标量参考只有五位小数，容差下限为 5e-6；数组文件中的不完整常量列忽略，全部完整输出列仍逐元素比较。
- 官方 FORCST 示例依赖尚未实现的 DELAY FIXED，因此本轮使用不含延迟的自定义 PySD 模型，不扩大功能范围。

重新生成 PySD 参考：

```bash
python tests/reference/generate_integrated_state.py
```

## 独立 Release profile

```bash
cmake --build <RELEASE_BUILD_DIR> --target profile-integrated-state --parallel
<RELEASE_BUILD_DIR>/tests/profile/profile-integrated-state.exe 100 1000 16
```

每个场景编译/运行 100 次，每次 1000 个 DT；数组为 16 个独立状态。SAVEPER 等于总时长，减少结果存储对状态热路径的干扰。输出总耗时、每次运行、每元素步、checksum、分配数和分配字节。

| 场景 | 元素 | 运行总 ms | ns/Run | ns/元素步 | 分配数 | checksum |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| integral_euler | 1 | 55.8858 | 558858 | 558.858 | 301000 | 50.95 |
| forecast_euler | 1 | 47.8402 | 478402 | 478.402 | 101400 | 23.3087072 |
| trend_euler | 1 | 56.0883 | 560883 | 560.883 | 101600 | -0.0373971 |
| integral_euler | 16 | 441.1156 | 4411156 | 275.697 | 601700 | 2175.2 |
| forecast_euler | 16 | 446.3065 | 4463065 | 278.942 | 302100 | 507.367660 |
| trend_euler | 16 | 553.7060 | 5537060 | 346.066 | 302300 | -0.345396793 |
| integral_rk4 | 1 | 202.1597 | 2021597 | 2021.597 | 1201000 | 51 |
| forecast_rk4 | 1 | 230.2528 | 2302528 | 2302.528 | 1001400 | 23.3083966 |
| trend_rk4 | 1 | 259.9683 | 2599683 | 2599.683 | 1001600 | -0.0373013 |
| integral_rk4 | 16 | 1792.3394 | 17923394 | 1120.212 | 2401700 | 2176 |
| forecast_rk4 | 16 | 1886.8329 | 18868329 | 1179.271 | 1802100 | 507.362981 |
| trend_rk4 | 16 | 2296.0051 | 22960051 | 1435.003 | 1802300 | -0.344430078 |

## 状态宏静态展开对照

当前 `profile-integrated-state` 额外覆盖 `VSMOOTH(input,2)` 与等价直接 INTEG，Euler/RK4、标量/16 元素各三轮均值：

| 场景 | 直接 INTEG ns/元素步 | 状态宏 ns/元素步 | 变化 |
| --- | ---: | ---: | ---: |
| 标量 Euler | 381.599 | 451.685 | +18.4% |
| 16 元素 Euler | 717.936 | 960.676 | +33.8% |
| 标量 RK4 | 1331.749 | 1592.862 | +19.6% |
| 16 元素 RK4 | 2873.605 | 3847.931 | +33.9% |

展开参数、时间和主返回变量参与普通依赖求值和历史记录，是主要额外成本；checksum 一致。详细分配、PySD 场景和测量边界见 [宏静态展开正确性与性能记录](static-macro-expansion.md)。

## 热点与冗余审查

- FORCST/TREND 在每个求值点分别读取 input 和 averageTime 一次，并保存到本阶段状态供内部速率使用；速率计算不再次执行输入公式。
- INTEG 的 rate 每个阶段计算一次，普通节点读取只返回当前积分值。
- 状态推进使用按槽位的速率工作区，不按变量名合并状态；多个内部状态不会互相覆盖。
- Stock 与 INTEG 共用 integratedValue/weightedRate 数值内核；StockFlows 仍只负责端点净速率。
- 下标工作区在多个计划间复用；里程表在最后元素后自然回绕为零，仅在维度数变化时重新分配/清零。
- 下标复用前后的分配计数相同，耗时处于噪声范围；计数器不覆盖 Qt 内部所有 malloc，因此不宣称有分配收益。
- 没有为状态函数增加全局缓存或跨 Run 可变对象。

## 公共路径复测

普通 Euler/RK4、数组、Delay 和 CachedValue checksum 均不变。Delay 数组每场景分配数仍为 201800；耗时与函数分派重构后的基线处于同量级。普通数组 Euler 本轮约 6643 ms/1000 Run，对比前一轮约 6313 ms 存在约 5% 计时波动，但新增 IntegratedState 代码在空计划时不执行元素循环，未发现重复数值工作，不作无证据优化。

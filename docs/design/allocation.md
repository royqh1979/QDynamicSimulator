# 分配函数设计

## ALLOCATE BY PRIORITY

该函数是只读纯计算，不需要 Run 状态、历史或 NodeType。请求与优先级的最后一维是同一个分配维，显式 size 必须等于该维长度。供给和宽度可以是标量或批次数组；请求和优先级缺少的批维按维度名广播，结果经过普通 assignment 对齐到目标布局。

实现位于 `formula/Allocation.cpp`。每个批次执行：

1. 拒绝负/非有限请求、非有限优先级、非正宽度和负供给；供给不少于总需求时仅满足请求，供给为零时返回全零。
2. 移除零需求并按优先级稳定降序排列，保留原始下标。
3. 根据优先级差/宽度计算下一优先级开始参与分配的供给距离，最大为当前请求量。
4. 活跃目标按剩余请求占比分配；每次推进到“某目标满足”“下一目标加入”或“供给耗尽”的最近事件并重算斜率。
5. 输出写回原始下标，不修改输入。

`ValueView` 将标量或数组参数映射到输出/批次坐标，避免先构造完整广播副本。函数结果的自然维序由供给、宽度、优先级和请求维组成，最终布局仍由 assignment 负责。

## ALLOCATE AVAILABLE

请求的最后一维是分配维；profile 的倒数第二维与该维一致，最后一维固定为 `[ptype, ppriority, pwidth, pextra]` 四个值。Vensim 写法 `pp[...,ptype]` 是完整 profile 的访问标记，求值时保留最后一维，而不是只取 ptype 列。

矩形、三角、正态和对称指数 profile 分别实现官方/PySD 的单调需求曲线。总分配随共同优先级单调不增；供给不足时先扩张有限括号，再执行 80 次二分，不需要优化器依赖或 Run 状态。供给充足/为零直接返回请求/零，零需求不分配。非法请求、ptype、pwidth 和供给明确失败。

`ptype+10` 的整数分配变体目前因本地资料未给出足够舍入/推进规则而明确拒绝，不按普通四舍五入猜测。其它数值动作和批维度使用与 ALLOCATE BY PRIORITY 相同的只读视图及 assignment 边界。

## ALLOC P / MARKETP

依据 [保存的 Wood 算法资料](../references/vensim/allocation-by-priority.md)，每个请求是中心为 priority、宽度为 width、面积为 request 的矩形。ALLOC P 返回市场优先级右侧的面积：`request * clamp((priority + width/2 - marketPriority)/width, 0, 1)`。

MARKETP 在全部满足和全零的优先级边界之间执行 80 次二分，使总面积等于供给。供给充足时返回最低左缘，供给为零时返回最高右缘。请求/优先级下标常量是完整数组的访问标记，不求成标量。两者支持相同批维度、纯只读执行，不保存跨 DT 求解状态。

## DEMAND AT PRICE

该函数直接读取请求、四值 profile 和 price，不需要 FIND MARKET PRICE 或任何 Run 状态。ptype 0 返回固定请求；1–4 复用对应连续需求曲线；5 使用官方常弹性公式：price>pwidth 时为 `q*(price/ppriority)^(-pextra)`，否则为 `q*(pwidth/ppriority)^(-pextra)`；pextra≤0 时按协议退化为固定请求。非法类型、非有限/负请求及非有限结果明确失败。批维度复用 ValueView，pp 的 ptype 下标标记保留完整 profile。

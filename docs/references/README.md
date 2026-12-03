# 参考文献本地存档

本目录保存设计所引用的公开文档，供离线核对。文档权利归原站点及作者所有；本地存档不改变其许可证，不作为本项目代码或图标素材使用。

| 本地文件 | 原始来源 | 用途 |
| --- | --- | --- |
| `xmile-1.1.html` | https://xmile.systemdynamics.org/1.1/xmile-v1.1.html | XMILE 1.1 目标规范，原始 HTML |
| `xmile-1.0-os.html` | https://docs.oasis-open.org/xmile/xmile/v1.0/os/xmile-v1.0-os.html | XMILE 1.0 正式规范，仅用于旧文件兼容核对 |

XMILE 文件为原始 HTML。Vensim 官方文档默认不提交下载副本；用户提供的求值顺序摘录和 `Vensim.chm` 仅保存于本地 `docs/references/vensim/`，该目录由 gitignore 排除。CHM 可通过 `hh.exe -decompile <输出目录> <CHM路径>` 解包核对函数协议；`22300.htm` 的 Summary List of Functions 已转换为 UTF-8 并保存为同目录的 `summary-list-of-functions.html`，供后续函数审计离线使用。原始 URL 未提供时明确标记为未知，不猜测来源地址。ALLOC P/MARKETP 所需的公开 Wood 算法正文摘要例外保存为 `vensim/allocation-by-priority.md`，来源和获取日期随文件记录，供后续审查复用。

VDF 二进制结构参考 Simlin 固定提交 `b85fb43824af0542226b33752327fdfa41fa6fd1`，来源为 `https://github.com/bpowers/simlin`。本地 `docs/references/vensim/simlin/` 保存 `vdf-format.md`、独立检查工具 `vdf_xray.py` 和 Apache-2.0 `LICENSE`，供格式审计和样例数值提取复用；该目录按上述本地参考资料规则不入库，不作为生产依赖。

设计引用入口为 `docs/design/vensim-xmile-mapping.md`。

## 测试模型固定快照

- 来源：https://github.com/SDXorg/test-models
- 固化提交：`21aab02739dc5187bc9564e4d3de14e575905d2f`（2025-03-14，`Add XMILE test for case insensitive treatment of logical operators. (#93)`）。
- 路径：`3rdparty/test-models`，该提交的 772 个跟踪文件以普通项目文件完整保存，不依赖 `.gitmodules`、gitlink、上游旧提交可用性或联网初始化。
- 用途：`tests/` 提供按单一功能划分的单元式模型，`samples/` 提供集成、互操作、性能验证和演示模型；其中的 XMILE、Vensim、Stella 文件及规范输出作为后续测试输入，不作为本项目图标或界面素材。
- 数值验证按用例对齐参考文件、软件版本、积分方法、DT 和 SAVEPER，并考虑文本有效数字。上游比较脚本的容差、缺列和时间网格处理不能替代本项目的严格断言。PySD 是可选独立参考实现，不是默认 CTest 依赖或唯一正确性标准。
- 许可证：MIT，见 `3rdparty/test-models/LICENSE`；快照保留上游版权和许可声明。
- 后续更新必须是有意识的完整快照替换，记录新的上游提交并运行全量回归；不得让上游更新静默改变测试输入。

## 项目测试模型

- `tests/data/wfinv.mdl`：用户提供的 Vensim Workforce and Inventory 示例，从本机 `R:/WFINV.MDL` 原样复制，用于 Flow 端点、开放 Cloud 和 Sketch 回归。入库文件与源文件的 SHA-256 均为 `95c41a97d3c3c897f802469aba4844ab47570483442323a37b42f0ae20a5f719`。
- 该文件是独立测试夹具，不属于 SDXorg 子模块，不作为代码、图标或界面素材；权利归原模型作者所有。

# 参考文献

本目录保存设计所引用的公开文档，供离线核对。文档权利归原站点及作者所有；本地存档不改变其许可证，不作为本项目代码或图标素材使用。

| 文件 | 原始来源 | 用途 |
| --- | --- | --- |
| `xmile-1.1.html` | https://xmile.systemdynamics.org/1.1/xmile-v1.1.html | XMILE 1.1 目标规范，原始 HTML |
| `xmile-1.0-os.html` | https://docs.oasis-open.org/xmile/xmile/v1.0/os/xmile-v1.0-os.html | XMILE 1.0 正式规范，仅用于旧文件兼容核对 |

XMILE 文件为原始 HTML。其它协议优先引用公开原始 URL，不以本机文档、帮助文件或软件安装目录作为仓库依赖。

VDF 二进制结构参考 Simlin 固定提交 `b85fb43824af0542226b33752327fdfa41fa6fd1`，公开来源为 `https://github.com/bpowers/simlin`，该参考不作为生产依赖。

设计引用入口为 `docs/design/vensim-xmile-mapping.md`。

## 第三方数值库

- Eigen 3.4.0：来源 `https://gitlab.com/libeigen/eigen.git`，以 `3rdparty/eigen` submodule 固定到标签提交 `3147391d946bb4b6c68edd901f2add6ac1f31f8c`。
- Eigen 主体使用 MPL2，完整第三方许可说明随子模块保存；项目通过轻量 CMake 接口目标使用其头文件，不启用上游测试或可选后端。
- 线性代数职责和构建边界见 `docs/design/linear-algebra.md`。

## 测试模型固定快照

- 来源：https://github.com/SDXorg/test-models
- 固化提交：`21aab02739dc5187bc9564e4d3de14e575905d2f`（2025-03-14，`Add XMILE test for case insensitive treatment of logical operators. (#93)`）。
- 路径：`3rdparty/test-models`，该提交的 772 个跟踪文件以普通项目文件完整保存，不依赖 `.gitmodules`、gitlink、上游旧提交可用性或联网初始化。
- 用途：`tests/` 提供按单一功能划分的单元式模型，`samples/` 提供集成、互操作、性能验证和演示模型；其中的 XMILE、Vensim、Stella 文件及规范输出作为后续测试输入，不作为本项目图标或界面素材。
- 数值验证按用例对齐参考文件、软件版本、积分方法、DT 和 SAVEPER，并考虑文本有效数字。上游比较脚本的容差、缺列和时间网格处理不能替代本项目的严格断言。PySD 是可选独立参考实现，不是默认 CTest 依赖或唯一正确性标准。
- 许可证：MIT，见 `3rdparty/test-models/LICENSE`；快照保留上游版权和许可声明。
- 后续更新必须是有意识的完整快照替换，记录新的上游提交并运行全量回归；不得让上游更新静默改变测试输入。

## 项目测试模型

- `tests/data/wfinv.mdl`：用户提供的 Workforce and Inventory 示例，用于 Flow 端点、开放 Cloud 和 Sketch 回归。入库文件的 SHA-256 为 `95c41a97d3c3c897f802469aba4844ab47570483442323a37b42f0ae20a5f719`。
- 该文件是独立测试夹具，不属于 SDXorg 子模块，不作为代码、图标或界面素材；权利归原模型作者所有。

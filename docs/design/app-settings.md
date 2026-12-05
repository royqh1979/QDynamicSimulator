# 应用设置与通用设置对话框

## 1. 范围与职责

通用 `SettingsDialog` 参考 RedPanda-Cpp 的页面注册、当前页切换和 OK/Apply/Cancel 交互，但目录使用左侧纵向图标 `QListWidget`，不使用树形分组。首版只实现 Application / Appearance：界面字体、字体大小、图标相对字体大小的缩放比例和语言。

- App Settings 是应用级配置，使用 `QSettings` 持久化，不属于 Document，不进入 QDS、MDL、XMILE、ChangeSet 或 undo/redo。
- 模型 Lock 只限制模型和画布编辑，不禁止打开或修改 App Settings。
- `SettingsDialog` 只负责页面注册、图标目录、页面切换和按钮状态，不知道 Appearance 的字段。
- `SettingsPage` 是页面接口：提供标题、图标、加载和应用；页面通过 changed 通知对话框启用 Apply。
- 页面 apply 返回是否成功。OK 在全部页面应用成功后关闭，任一失败则保持打开；Apply 应用全部页面并保持打开，失败时保留 dirty 状态。Cancel 只关闭未应用的编辑，不回滚已经 Apply 的设置。存在未应用修改时切换页面必须提示：Apply 成功后切换，Discard 重新加载全部页面并放弃未应用值，Cancel 留在原页；Apply 校验失败同样留在原页。
- `AppearanceSettingsPage` 只负责控件、校验、保存和发出 applied；MainWindow 负责把设置应用到现有窗口，避免页面对具体窗口结构产生依赖。

## 2. 对话框布局

```text
Settings
├─ 左：图标 + 页面名称的纵向 QListWidget
└─ 右：当前页标题
   ├─ QStackedWidget 当前页面
   └─ OK / Apply / Cancel
```

目录一项一页，没有隐藏父节点或索引转换。页面由 Qt 父子关系拥有，对话框不手工建立另一套拥有权。默认选择第一页；没有页面时不允许 OK/Apply。

## 3. Appearance 设置

`AppearanceSettings` 是值对象，字段如下：

| 字段 | QSettings 键 | 默认值与约束 |
| --- | --- | --- |
| fontFamily | appearance/fontFamily | 当前 QApplication 字体 family；中文 Windows 新装默认 Microsoft YaHei；非空 |
| fontPixelSize | appearance/fontPixelSize | 当前 QApplication 字体经 QFontInfo 得到的 pixelSize；6–96 |
| iconSizeScale | appearance/iconSizeScale | 1.2；允许 1.0–4.0 |
| language | appearance/language | `system`；另支持 `en`、`zh_CN`，非法值回退 `system` |

中文 Windows 只在新装或配置缺失时使用 Microsoft YaHei，已保存的字体选择不被覆盖。界面字号直接使用像素单位，通过 `QFont::setPixelSize()` 应用，不使用 pointSize 作为设置值。工具栏图标边长为 `qRound(fontPixelSize * iconSizeScale)`，因此比例为 1 时图标边长等于字体像素大小，默认 1.2 表示图标为字体的 1.2 倍。这里的像素是 Qt 当前逻辑 DPI 下的设备无关像素，不额外乘 devicePixelRatio。

- 字体和图标大小在 Apply/OK 后立即生效。MainWindow 更新全部 QToolBar 和 QDockWidget，通知 Scene 重新按 Document 中各元素的 FontStyle 计算标签字体、几何、障碍和连接路径，并刷新现有 Qt Charts 的标题、图例和坐标轴字体；Document 中显式设置的元素字体仍优先于应用默认字体。
- 语言只保存在 App Settings，重启后由 `installApplicationTranslation()` 应用。`system` 继续沿用系统中文判断，`en` 不安装中文翻译，`zh_CN` 强制安装。首版不做半完成的动态语言切换；对话框明确显示“语言修改在重启后生效”。后续若要求立即切换，必须为全部窗口和页面建立统一 retranslateUi 路径，不能仅替换菜单文本。
- Appearance 页使用 QFontComboBox、QSpinBox、NumericSpinBox 和语言 QComboBox。配置项显示为 Icon Zoom Ratio，比例文本去除无意义尾随零（例如 1.2 而非 1.20）。语言项为 System default、English、Chinese，实际保存稳定代码而不是显示文本。

## 4. 入口与启动顺序

Tools → Settings... 打开通用对话框。应用启动先设置 Organization/Application 元数据，再由翻译入口读取语言，MainWindow 创建工具栏和 Scene 后读取并应用字体及图标比例。新建 MainWindow 使用同一份持久化设置，不复制用户配置。

## 5. 验收

- 图标目录没有树节点，页面切换、Apply、OK、Cancel 和 dirty 状态正确。
- 字体 family/size 立即影响应用及现有 DiagramItem，显式元素 FontStyle 不被覆盖；所有 ToolBar 使用计算后的同一图标尺寸。
- 比例非法值、字体大小非法值和未知语言回退到默认值；设置跨 MainWindow 和重启持久化。
- 语言选择只改变持久化配置，当前进程不假装完成动态重译。
- Variable/Stock SVG 不使用 text/font 元素，V、S 与其它轮廓同为路径线条并继承统一 stroke-width。
- 覆盖打开设置不改变 Document、undo 栈、Lock、Run 或模型编译修订；完成可重复设置对话框 profile 和 Release/Debug 全量回归。

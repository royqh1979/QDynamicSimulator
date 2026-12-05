# 应用设置 Profile

## 场景

使用 Windows、MinGW GCC 8.1.0、Qt 5 静态 Release，直接运行：

```bash
cmake --build <RELEASE_BUILD_DIR> --target profile-editor --parallel
<RELEASE_BUILD_DIR>/tests/profile/profile-editor.exe 1000
```

`app_settings_dialog` 每轮创建真实 `SettingsDialog`，注册并加载 `AppearanceSettingsPage`，检查图标目录和页数，选择第一页后 Cancel。共执行 1000 轮，不写 QSettings，也不启动模态事件循环。输出字段为操作名、轮数、总毫秒和每轮微秒；轮数必须等于 1000。

该场景用于发现页面注册、QSettings 读取、字体控件初始化和图标目录分配的异常，不测量用户点击 Apply 后的全窗口重绘。Apply/Cancel、字体和图标即时更新、持久化、非法值及语言边界由 `TestEditor::appSettingsDialog()` 验证；SVG 线条一致性由 `TestIcons::variableAndStockUseOnlyStrokes()` 验证。

## 结果

| 轮次 | 总耗时 | 每轮耗时 | 校验 |
| --- | ---: | ---: | --- |
| 第一轮 | 22748.6 ms | 22748.6 μs | 1000/1000 |
| 第二轮 | 18620.6 ms | 18620.6 μs | 1000/1000 |

两轮均通过完整编辑器 profile 综合校验，`scalar_literal_diagram_updates=0`。第一轮系统负载较高，第二轮多项未修改场景同步大幅缩短，因此仅保留原始结果，不把不同负载下的墙钟时间直接解释为收益或回退。最终 Release、Debug 均为 31/31 测试通过。

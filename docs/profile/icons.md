# SVG 图标性能与验证

## 范围与方法

- 资源：`src/app/resources/icons.qrc`，54 个极简单色 SVG。
- 测试：`test-app --suite=TestIcons` 逐个创建 QIcon，并实际渲染 24×24 与 48×48 像素，覆盖静态 Qt SVG 插件和资源路径；另断言 Variable/Stock 不含 text 或字体属性，V/S 与轮廓共用 1.7 线宽。
- Profile：`profile-icons` 对全部图标执行 100 轮 24×24 渲染，共 5400 次。
- 环境：MinGW GCC 8.1.0，Qt 5.15.18 静态 Release，Windows 11，R: 内存盘。

运行：

```bash
cmake --build <RELEASE_BUILD_DIR> --target test-app profile-icons --parallel
<RELEASE_BUILD_DIR>/tests/app/test-app.exe --suite=TestIcons
<RELEASE_BUILD_DIR>/tests/profile/profile-icons.exe
```

## 结果

| 操作 | 数量 | 总耗时 ms | 每次 μs |
| --- | ---: | ---: | ---: |
| SVG 图标加载与渲染（原 48 图标基线） | 4800 | 686.812 | 143.086 |
| SVG 图标加载与渲染（现 54 图标） | 5400 | 785.851 | 145.528 |

全部 54 个图标在 Release 资源测试中通过，无空图标或渲染失败；Variable/Stock 的 V/S 已改为路径线条，不依赖字体。

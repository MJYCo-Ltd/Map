# Map

基于 Qt、OpenSceneGraph（OSG）和 osgEarth 的二维与三维地图渲染平台。支持地图标绘、卫星与星空显示、多视口跟踪、模型拾取和 HUD 交互，可通过 Qt Widgets 或 Qt Quick 接入。

[设计模式与实现方法](docs/Design.md) · [编译与回归验证](docs/Testing.md) · [Widgets 示例](LoadMap/main.cpp) · [Qt Quick 示例](LoadQmlMap/main.cpp)

![LoadMap 地图渲染示例](LoadMap/LoadMap.png)

## 快速开始

1. 准备 [Windows 依赖库及数据](https://github.com/MJYCo-Ltd/VersionMath_Map_Depend) 和 [VersionMath](https://github.com/MJYCo-Ltd/VersionMath)，在 [Path.pri](Path.pri) 中将 `NEWGL3PATH` 指向本机 SDK 根目录。
2. 在 Qt Creator 中打开 [Map.pro](Map.pro)，选择 Qt 与 MSVC x64 套件，按工程顺序构建核心库、插件和 `LoadMap`。
3. 确认 `../Bin` 中有配套的 `Data` 和 `MapPlugin`，运行 `LoadMap`。使用 Qt Quick 时，再单独构建 [LoadQmlMap.pro](LoadQmlMap/LoadQmlMap.pro)。

## 开发入口

| 想做什么 | 从这里开始 |
| --- | --- |
| 新增绘制节点或地图标绘 | [模板继承与扩展点](docs/Design.md#节点模板) · [地图线示例](docs/Design.md#一条地图线如何绘制) |
| 排查帧更新、回收或换图问题 | [帧更新与线程边界](docs/Design.md#帧更新与线程边界) · [地图与视口](docs/Design.md#地图与视口) |
| 接入插件或运行测试 | [插件契约](docs/Design.md#插件契约) · [NodeFrame 验证指南](docs/Testing.md) |

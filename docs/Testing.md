# Windows 编译与回归验证

[返回首页](../README.md) · [设计文档](Design.md) · [运行方式](#运行方式) · [回归覆盖](#回归覆盖) · [故障排查](#故障排查) · [已验证范围](#已验证范围)

## 构建准备

1. 在项目根目录使用已加载 MSVC x64 环境的 PowerShell。Windows 下 [SoftSDK.pri](../SoftSDK.pri) 读取 [Path.pri](../Path.pri) 的 `NEWGL3PATH`。复用 [Map.pro](../Map.pro) 的 qmake 构建目录，按需增量编译 Debug 目标。
2. 确认 `Lib` 有本次的 `OsgExternd.dll`、`SceneCored.dll`、`Plotd.dll`、`Toold.dll` 和 `ExternShaped.dll`。`../Bin/Data` 需要配套的 `GLSL` 目录及 `fonts/courbi.ttf`。
3. [run.ps1](../tests/NodeFrame/run.ps1) 从构建目录的 `Makefile` 读取 qmake，生成并编译 [NodeFrame.pro](../tests/NodeFrame/NodeFrame.pro)。脚本读取 qmake 输出的 `NodeFrame.sdk`，优先加载对应 SDK 的 DLL。若 jom 不在 PATH 内，传入 `-Jom` 指定已有的可执行文件。

## 运行方式

将 `$build` 换成已有的构建目录。下列命令按验证范围选一条即可。

```powershell
$build = 'build/Desktop_Qt_6_11_1_MSVC2022_64bit-Debug'
pwsh -NoProfile -File tests/NodeFrame/run.ps1 -BuildRoot $build
pwsh -NoProfile -File tests/NodeFrame/run.ps1 -BuildRoot $build -OpenGL
pwsh -NoProfile -File tests/NodeFrame/run.ps1 -BuildRoot $build -Maps
pwsh -NoProfile -File tests/NodeFrame/run.ps1 -BuildRoot $build -Quick
pwsh -NoProfile -File tests/NodeFrame/run.ps1 -BuildRoot $build -Plugins
```

| 选项 | 用途 | 额外条件 |
| --- | --- | --- |
| 不加开关 | 节点、资源、观察者与生命周期等基础回归 | 无需 OpenGL |
| `-OpenGL` | 基础回归、FBO 出图、闪烁像素、视口与截图 | Qt 和 OSG 能使用兼容的桌面 OpenGL |
| `-Maps` | 包含 `-OpenGL`，验证地图、图层、标绘与多视口 | 已构建地图相关插件，配好测试数据 |
| `-Quick` | 单独验证 Qt Quick 的场景归属、重试及重建出图 | 复用地图插件准备步骤，要求桌面 OpenGL 3.3 或更高 |
| `-Plugins` | 完整联测，先运行插件和地图用例，成功后另启进程运行 Qt Quick | 在地图依赖基础上另需 Debug 版 Pick、Analysis 和 Measure |

完整联测应同时满足退出码为 0、`NodeFrame: 0 failure(s)`、OpenGL、Plugins、Maps 与 Quick 各自的 `PASS` 回执，并且没有 `detected OpenGL error`。仅有基础回归通过不能证明已经成功出图。

### 插件与数据

先增量构建 Debug 版 Map、MapShape、SceneShape、SatelliteShow 和 SpaceBackGround 插件。脚本在构建目录的 `tests/NodeFrame/map-runtime` 下为本轮 DLL 和现有 `../Bin/MapPlugin/Plot/NodeFactory.dll` 建立同卷硬链接，用目录联接访问 `../Bin/Data`。数据目录需包含 `Earth/Projected.earth`、`Earth/Geocentric.earth`、`ProjData/proj.db` 和 `GdalData`。

脚本只在 `tests/NodeFrame/plugin-runtime` 中模拟缺库、错误导出、清单冲突和依赖恢复。保留先跑插件再跑地图的顺序，以覆盖 DLL 别名对后续场景的影响。回归检查工具切换失败、重复取消、拾取结果迟到、双场景主子窗口归属、QML 条目重绑与销毁，以及活动工具所在场景关闭后另一场景继续渲染。

独立的 `mapshape-only` 目录先提供 MapShape，再分步恢复绘制和图片插件。真实工厂、`ExternShape`、`CSimpleLabel` 和 `CPlotMap` 共同验证依赖缺失、无残留图层、同场景重试和跨场景隔离。

### Qt 软件 OpenGL

Windows 上，Qt Quick 出图须确保 Qt 与 OSG 使用同一份桌面 OpenGL 3.3 或更高版本的实现。Qt 自动选择 `opengl32sw.dll` 时，OSG 仍可能通过系统 `opengl32.dll` 取不到当前上下文，旧绘制路径曾出现访问冲突 `0xC0000005`。测试在绘制前输出两端的版本、厂商和渲染器。若实现不一致，图形回归返回失败。未就绪路径能跑完三帧只说明条目仍可安全释放。

当前桌面仅支持 GDI OpenGL 1.1 时，可在原命令后加 `-QtSoftwareRoot` 和一个与 Qt 安装在同一卷的可写临时目录。脚本从 qmake 所在目录选用 `opengl32sw.dll`，在独立目录中将它硬链接为 `opengl32.dll`，只复制本次生成的测试程序，结束后清理临时文件。Qt 自带的 Mesa 11.2.2 默认提供 OpenGL 3.0。软件测试先用 WGL 创建真实的 3.3 核心上下文完成 Qt 探测，再核对实际版本。驱动不支持时仍返回失败。

软件模式在启动时让 osgEarth 对同一个 WGL 核心上下文执行一次能力查询，随即恢复原窗口接口。若 osgEarth 另开默认窗口探测，可能按 GLSL 1.30 生成 `TMSImageLayer` 着色器，接口块编译失败后地形绘制曾触发访问冲突。验收时确认日志包含 `GLSL=330 core=1` 或等效的更高版本，Qt、OSG 与实际绘制上下文版本一致。

## 回归覆盖

### 节点、资源和场景

- [节点回归](../tests/NodeFrame/main.cpp) 在真实渲染队列处理颜色期间暂停回调，跨线程设置颜色、光照、裁剪和点选，检查当前帧的旧值及下一帧的新值。几何回归在转换回调内替换点集，验证两帧顶点、越界查询和跨节点隔离。图片、文字及附着标签分别检查调用时的请求值和帧后的 OSG 掩码。旧实现会漏掉下一帧颜色和混合变化，并在调用时直接改掩码。
- [能力和传感器回归](../tests/NodeFrame/main.cpp) 对照实际装到节点上的 `StateSet`、另一个实例和缓存原型。闪烁原型本身包含红色和 1 秒间隔，断言它们保持默认值。另检查组合创建与移除、手工状态保留、平整区域上限与索引复用、同帧重建、脉冲方向与零值、背面剔除和置顶查询的帧交接。
- 其余回归覆盖大气与深度状态、闪烁组、LOD 重试、图片隔离及延迟加载、文字点选，并通过生产队列、节点工厂和 Qt 场景验证并发投递、回调内重入和撤销、地址复用、重新挂载、双向解绑、跨线程回收、插件缺失后重试、启动前关闭、渲染回调内请求关闭及场景重建。
- [工厂回归](../tests/NodeFrame/FactoryLifecycle.hpp) 覆盖附着通知中撤销与重订、宿主与标签两种回收顺序、外层地图节点回收后内部几何继续工作、转换器替换，以及 HUD 点击、双击和拖动中的退订与旧控件失效。另验证跨组循环拒绝、多父组、跨线程结构操作、光照与显隐回调重入。
- [场景回归](../tests/NodeFrame/SceneLifecycle.cpp) 在真实窗口事件中验证回调内退订和外部线程等待在途回调。
- [地图和工具回归](../tests/NodeFrame/MapSwitch.cpp) 覆盖排队拾取时同址重订、回调中删除并重建图层、位置节点绑定与解绑、卫星原图层失效、跟踪目标替换与回收、跟踪视角帧交接、跨场景拒绝以及切图后取消跟踪。
- [工厂输入回归](../tests/NodeFrame/FactoryValidation.hpp) 使用真实场景检查空指针、错误接口、无实际节点、跨场景借用、重复登记和关闭销毁。
- [视域回归](../tests/NodeFrame/FactoryLifecycle.hpp) 对比同状态位的两组节点、组外节点及缓存对象，检查组光照、同帧取消、重新挂接、归属切换和组销毁。[真实插件回归](../tests/NodeFrame/MapSwitch.cpp) 将同一地图位置挂在视域相机和图层上，核对深度附件、投影参数与拾取 ID 的跨场景隔离，并确认解绑后图层和绘制对象保留。LOD 等待子节点时检查父组没有重复提交状态，挂接时检查两个新子节点各提交一次光照。
- [图片用例](../tests/NodeFrame/MemoryImages.hpp) 覆盖复制与移动、长度校验、行序、外部缓冲失效、多来源切换、失败重试和实例样式隔离。
- [资源用例](../tests/NodeFrame/ResourceCache.cpp) 验证四个加载线程与清理线程并发运行、多场景隔离、强引用保活、最后一个引用释放、字体复用和模型刷新。模型用例实际写入并读回本地 `.osgt`，通过代理的 `addChild()` 控制新旧回调顺序，包括加载器销毁后的回调。坏图和缺图用例会产生 `retry.png`、`retry.bmp` 的预期读取错误，并检查文件修复后能否重试成功。

### 离屏出图与 Qt Quick

`-OpenGL` 在两轮场景中各渲染四帧，首轮另做 11 帧双视口验证，检查视点、Home 返回、投影比例、背景、并发设置和截图启停。前两帧完成后才向观察者派发截图，检查像素副本独立。第三帧排队后退订并在同一地址重订，旧截图、眼点和视线消息必须丢弃，第四帧应正常交付。关闭后验证副本仍可读，并检查共享上下文与双缓冲纹理的释放和重建。

[闪烁像素回归](../tests/NodeFrame/FlashPixels.hpp) 使用现有 GLSL 和离屏 FBO，在固定相位读取三块区域的像素，验证关停、重启、改色、改频、子节点能力及组间隔离。

[Qt Quick 回归](../tests/NodeFrame/QuickLifecycle.cpp) 可用 `-Quick` 单独运行，复用地图插件准备步骤，在构建目录的 `tests/NodeFrame/quick-runtime` 内运行。先验证渲染器交叠、条目与渲染器两种销毁顺序、显式删除和转绑。准备失败用例用空尺寸触发实际失败，验证定时重试、次数上限、恢复出图和旧渲染器退出后迟到请求失效。随后用 `QQuickRenderControl` 检查同一上下文、同组和跨组重建后的实际像素、业务节点及拾取 ID，并验证另一场景持续出图。同一上下文直接让原窗口失效并重新初始化。Qt 6 的 `invalidate()` 可保留原图形设备，切换上下文时需保留同一条目、重建离屏窗口与渲染控制器，并在同步后断言 Qt Quick 实际采用了请求的上下文。

### 地图与视口

[地图回归](../tests/NodeFrame/MapSwitch.cpp) 使用真实插件和离屏渲染，覆盖二三维往返、同帧取消、加载失败后原路径重试、同维换图、图层迁移与移除、跨场景拒绝、卫星和轨道显隐、场景重建及首次加载前创建图层。显隐用例核对同名业务层优先、单参数切换、明确设值、迁移和同名替换隔离。

用真实 `oe.rex.createchild` 任务阻塞回收，验证两个场景各自能换出 4 张地图，满额后合并、失败保留与取消。满额期间另连续提交 10 个不同候选，在清理缓存前检查被替换实例已释放，并记录每次返回时仍存活的候选峰值。放行并清理闲置缓存后旧图弱引用失效。关闭用例在队列繁忙时要求 1.8 秒内返回，检查旧图仍存活，放行后无后续渲染帧也要释放。测试任务退出时，其他 SDK 工作可能仍在继续。先停帧并等待整个队列空闲，调用 `ClearNoUse()` 清理闲置缓存，再检查弱引用和恢复渲染后的生效地图。固定渲染若干帧无法证明回收已完成。

重挂用例对照常驻位置节点验证变换和地平线裁剪，检查重复添加、同帧撤销、多图层独立挂接、地形绑定及旧回调迟到通知。多视口用例检查主窗口、附加视口和等待上下文的子窗口，覆盖窗口删除重建、跟踪路径、自转期间换图、独立视点恢复和双场景隔离。[视点回归](../tests/NodeFrame/MapSwitch.cpp) 在渲染线程向主视口和附加视口的实际操作器发送覆盖各自焦点的地形更新，分别在同维换图、退出自转和手动平移后核对回调返回时及后续帧的地理焦点与距离。

地图联测还检查首帧前图层显隐、覆盖网格及颜色重建、并发位置和地形更新、三维首次加载前的日期与大气显隐、夜间光照、主视口定位、鼠标事件顺序与换图隔离，以及示例清层时保留同层的其他内容。

## 故障排查

### 编译和插件加载

- 若编译中先出现 PDB 通信错误 `C1090`，随后出现 `D8027` 无法执行 `c2`，先检查现有 VS 是否正在维护。若同一安装目录下的 `VsDevCmd.bat` 或 `c2.dll` 暂时缺失，等工具恢复，再重新加载 x64 环境，核对 `VCToolsVersion`、编译器和链接器路径后增量编译受影响模块。保留原 Qt 构建目录及 `Path.pri`。
- 若程序在入口前报 `0xC0000139`，先核对实际加载的 DLL 和缺失的导出函数。本机系统目录的旧版 `zlib1.dll` 缺少配套 GDAL、libpng 所需的符号。
- 插件报 127 时先核对实际加载的绝对路径与导出，`SetDllDirectory` 会改变 DLL 搜索顺序。Windows 日志出现 `Pickd.so` 时，检查平台宏与头文件顺序。[ISceneCore.h](../Inc/ISceneCore.h) 同时识别编译器的 `_WIN32`，使未先包含 Qt 头文件的模块也能选择正确的 DLL 后缀。

### 图形上下文和视点

- 普通 Qt 视口绑定非零 FBO，读写目标使用 `GL_COLOR_ATTACHMENT0`。若误用 `GL_BACK`，OSG 可能在 `RenderBin::draw` 后报告 `invalid operation`，即使进程退出码为零，脚本也会判定失败。
- 若换图后距离漂移，先对比 `handleTileUpdate()` 前后的焦点、距离和相机位置。旧实现中，地形瓦片加载后 SDK 沿视线重新求交，一次回调就使主视口距离从 150,000 米变为约 155,192 米，相机位置几乎不变。下一次换图会保存这个已经偏移的视点。只在换图当帧恢复一次视点无法覆盖后续到达的瓦片。
- 调试地图回归时，先用 [run.ps1](../tests/NodeFrame/run.ps1) 启动 `-Maps`，再附加到本次 `NodeFramed.exe` 子进程。直接用 CDB 启动可能优先加载共享 `Bin` 中的旧库或系统 `zlib1.dll`，导致入口点错误 `0xC0000139`。可用 `ModLoad` 核对核心库来自工程 `Lib`，`zlib1.dll` 来自 `Path.pri` 指定的 SDK。一次带临时诊断的中间版本曾发生访问冲突 `0xC0000005`，没有可用的崩溃堆栈。移除诊断并完成视点恢复修正后，附加 CDB 和普通运行均未复现，原因尚未确定。

## 已验证范围

本机 Qt 6.11.1、MSVC 14.52 x64 Debug 和 Qt 自带 Mesa 11.2.2 OpenGL 3.3 核心模式下，`NodeFrame` 和完整 `-Plugins` 联测均报告 0 失败。完整联测中两轮生命周期共 8 帧，额外视口回归 11 帧。插件和地图回归均通过，连续切图时每次请求返回后仍存活的候选峰值为 1。独立进程通过 Qt Quick 归属、失败重试及上下文重建出图验证。上述出图结果只覆盖离屏软件渲染。

`LoadMap` 和 `LoadQmlMap` 均已单独编译。以上验证未覆盖远程地图服务、完整业务数据集、硬件 OpenGL、可见窗口交互、VR 和通用 OSG 后台分页器的实际调度。其他设计限制见[已知边界](Design.md#已知边界)。

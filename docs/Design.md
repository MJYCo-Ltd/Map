# Map 设计文档

[返回首页](../README.md) · [设计模式](#设计模式) · [设计方法](#设计方法) · [节点模板](#节点模板) · [地图线示例](#一条地图线如何绘制) · [验证指南](Testing.md)

[帧更新](#帧更新与线程边界) · [生命周期](#生命周期与观察者) · [资源](#资源与渲染状态) · [地图与视口](#地图与视口) · [插件](#插件契约) · [Qt Quick](#qt-quick) · [已知边界](#已知边界)

项目用 **C++ 类模板复用节点实现**，用 **虚函数固定帧内步骤并开放扩展点**，用 **运行时插件选择具体类型**。例如，一条地图线把地理坐标转换交给地图节点，把顶点和线型绘制交给普通线节点。两者复用同一套节点调度与退役机制。

## 模块职责

| 模块 | 管理的对象或状态 | 主要入口 |
| --- | --- | --- |
| SceneCore | 场景、窗口、视口、渲染线程和场景级资源缓存 | [GetSceneCore](../SceneCore/SceneCore.cpp) → [CSceneGraphManager](../SceneCore/SceneGraph/SceneGraphManager.cpp) → [QtSceneGraph](../SceneCore/SceneGraph/QtSceneGraph.cpp) |
| Inc | 对外接口、节点实现模板、渲染回调和观察者登记 | [ISceneGraph](../Inc/SceneGraph/ISceneGraph.h)、[ImplSceneNode](../Inc/Inner/ImplSceneNode.hpp)、[IRender](../Inc/Inner/IRender.h) |
| Plot | 场景内节点登记、地图与图层、具体图形和卫星显示 | [CPlotManager](../Plot/PlotManager/PlotManager.cpp)、[CMap](../Plot/Map/Map.cpp)、[SatelliteShow](../Plot/SatelliteShow/SatelliteShow.cpp) |
| OsgExtern | 闪烁、平整等可组合能力的创建及实现 | [NodeAbilityManager](../OsgExtern/NodeAbilityManager.cpp)、[ImplNodeAbility](../OsgExtern/ImplNodeAbility.hpp) |
| Tool | 当前工具、事件处理器和拾取结果派发 | [工具选择器](../Tool/ToolSelector/ToolSelector.cpp)、[拾取派发](../Tool/Pick/PickDispatch.h) |
| ExternShape、示例程序 | 组合现有节点，管理业务对象与图层的关联 | [地标](../ExternShape/MapPlaceNode.cpp)、[Widgets](../LoadMap/mainwindow.cpp)、[Qt Quick](../LoadQmlMap/PlotMap.cpp) |

## 设计模式

| 模式 | 解决的问题 | 项目中的实现 |
| --- | --- | --- |
| 模板方法 Template Method | 固定帧内执行顺序，让派生类只扩展特定步骤 | [ImplCommonSceneNode](../Inc/Inner/ImplCommonSceneNode.hpp) 固定 `FrameCall()`，[ImplSceneShape](../Inc/Inner/ImplSceneShape.hpp) 再固定 `UpdateNodeFrame()`。具体图形实现 `UpdateShape()` 等钩子。 |
| 工厂 Factory | 按接口创建节点，集中校验与回收 | [CMapNodeFactory](../Plot/PlotManager/MapNodeFactory.cpp) 根据清单调用插件导出，检查实例并登记。[PlotCreate](../Inc/Plot/NodeCreate.h) 为调用方提供带类型检查的入口。 |
| 组合 Composite | 通过同一节点接口组织组和叶子 | [ImplSceneGroup](../Inc/Inner/Common/ImplSceneGroup.hpp) 也是场景节点。允许多父组，业务关系形成有向无环图，添加前检查自环和祖先环。 |
| 策略 Strategy | 让通用几何适应不同坐标转换算法 | [IGeometry](../Inc/Plot/SceneShape/IGeometry.h) 接受 `DealPoint`。[地图几何模板](../Inc/Inner/ImplMapSceneGeometry.hpp) 提供按地图和地形转换的 `Conversion()`。 |
| 观察者 Observer | 向多个接收方派发输入、拾取和节点关联通知 | [ObserverList](../Inc/Inner/ThreadSafety/ObserverList.h) 保存订阅身份，派发前确认资格，允许回调内退订。 |
| 命令 Command | 将场景树修改推迟到 OSG 更新阶段 | [CModifyNode、CReplaceNode](../Inc/Inner/OsgExtern/OsgExtern.h) 把动作和目标封装为 `osg::Operation`，经 [QtRender](../SceneCore/SceneGraph/QtRender.cpp) 的 `AddUpdateOperation()` 提交。 |
| 享元 Flyweight | 让相同渲染配置的节点共享基础状态 | [CResourceLod](../SceneCore/SceneGraph/ResourceLoadExtern.cpp) 按状态位缓存 `StateSet`。节点需要实例参数时才创建独立状态。 |
| 代理 Proxy | 先提供模型节点，实际资源就绪后再挂接 | [MyProxyNode](../SceneCore/SceneGraph/ResourceLod.cpp) 继承 `osg::ProxyNode`，只允许当前请求发布加载结果。 |
| 适配器 Adapter | 将 Qt 输入转换成 OSG 事件 | [QtFBOWindow](../SceneCore/Window/QtFBOWindow.cpp) 使用 [QtEventdMap](../SceneCore/Window/QtEventMap.cpp) 转换键值、鼠标按钮和滚轮方向，再写入 OSG 事件队列。 |
| 外观 Facade | 给应用提供统一的场景访问入口 | [ISceneGraph](../Inc/SceneGraph/ISceneGraph.h) 通过 `GetMainWindow()`、`GetPlot()`、`GetMap()` 和 `GetTool()` 提供当前场景的服务。 |
| 单例 Singleton | 复用进程内的事件映射表 | [QtEventdMap::GetInstance()](../SceneCore/Window/QtEventMap.cpp) 返回函数局部静态实例。地图、视口和资源缓存各自归所属场景管理。 |

## 设计方法

| 方法 | 选择依据与约束 |
| --- | --- |
| 泛型编程与运行时多态 | 接口类型 `T` 决定节点具备哪些操作，模板实现复用公共逻辑，虚函数负责具体帧步骤，插件决定运行时创建哪一种节点。见[节点模板](#节点模板)。 |
| 按职责组合对象 | 地图节点与绘制节点分别处理坐标和几何。闪烁、平整通过能力对象叠加，避免为每种效果组合新增派生类。见[地图线示例](#一条地图线如何绘制)。 |
| 单一写入方与帧快照 | 业务线程更新请求和变化标记，渲染线程应用 OSG 状态。每个节点独立捕获快照。见[帧更新与线程边界](#帧更新与线程边界)。 |
| 多生产者、单消费者 | 多线程投递，渲染线程按批次去重并在锁外派发。点击保留顺序，移动只合并相邻事件。见[地图与视口](#地图与视口)。 |
| RAII 与显式所有权 | 锁和强引用由作用域管理。业务节点由工厂持有，弱引用与订阅登记用于识别失效对象。见[生命周期与观察者](#生命周期与观察者)。 |
| 共享数据与实例状态分离 | 共用图片、几何模板和基础渲染状态，按需复制或覆盖实例参数。见[资源与渲染状态](#资源与渲染状态)。 |
| 先校验再切换 | 地图和工具先验证候选，成功后切换，失败保留上一次有效状态。见[插件契约](#插件契约)。 |
| 有界回收与退避重试 | 给换出地图设置保活上限，给 Qt Quick 初始化设置重试次数和间隔。两者的恢复条件分别见[地图回收](#地图回收)和 [Qt Quick](#qt-quick)。 |

## 节点模板

[`ImplSceneNode<T>`](../Inc/Inner/ImplSceneNode.hpp) 同时继承接口 `T`、`IOsgSceneNode` 和 `RenderCall`，同一个节点由此提供业务接口、OSG 节点操作和帧回调。以 `CSceneLine` 为例，`T` 是 `ILine`。这种写法让不同接口复用同一层实现。

**类模板决定复用哪些代码，模板方法决定这些代码的执行顺序。** 下图的实线从基类指向派生类，省略辅助接口和各层的模板参数。虚线表示对象之间的调用关系。

```mermaid
flowchart TD
    Base["ImplSceneNode"] --> Common["ImplCommonSceneNode"]
    Base --> Geo["ImplMapSceneNode"]
    Common --> Group["ImplSceneGroup"]
    Common --> Shape["ImplSceneShape"]
    Common --> Image["CSceneImage"]
    Group --> Map["CMap"]
    Shape --> Geometry["ImplSceneGeometry"]
    Shape --> Sensor["ImplSceneSensor"]
    Geometry --> Line["CSceneLine"]
    Sensor --> Box["CSceneBox"]
    Geo --> Location["CMapLocation"]
    Geo --> MapGeometry["ImplMapSceneGeometry"]
    MapGeometry --> MapLine["CMapLine"]
    MapLine -.->|"GetDrawLine() 返回 ILine"| Line
```

### 如何选择基类

| 新增对象 | 直接参考 | 适合扩展的位置 |
| --- | --- | --- |
| 有显隐、点选、光照的普通节点 | [CSceneImage](../Plot/SceneShape/DrawShape/SceneImage.h) 继承 `ImplCommonSceneNode<IImage>` | 在 `UpdateNodeFrame()` 中应用专有属性。 |
| 使用点集的几何图元 | [CSceneLine](../Plot/SceneShape/DrawShape/SceneLine.h) 继承 `ImplSceneGeometry<ILine>` | 图形模板已固定 `UpdateNodeFrame()`。按需扩展 `CreateShape()`、`UpdateShape()` 和颜色处理。 |
| 传感器 | [CSceneBox](../Plot/SceneShape/DrawShape/SceneBox.h) 继承 `ImplSceneSensor<IBoxSensor>` | 复用 `UpdateSensorFrame()` 的通用逻辑，在 `UpdateShape()` 生成几何。 |
| 管理子节点的组 | [ImplSceneFlashGroup](../Inc/Inner/Common/ImplSceneFlashGroup.hpp) 继承 `ImplSceneGroup<T>` | 复用成员登记，在帧内合并组状态和实例 uniform。 |
| 地理位置或覆盖图 | [CMapLocation](../Plot/MapShape/DrawShape/MapLocation.cpp) 继承 `ImplMapSceneNode<IMapLocation>` | 在 `ApplyMapFrameProperties()` 应用位置等属性，地形和瓦片变化由地图模板调度。 |
| 复用普通图元的地图标绘 | [CMapLine](../Plot/MapShape/DrawShape/MapLine.h) 继承 `ImplMapSceneGeometry<IMapLine>` | 在 `PrepareDependencies()` 取得同场景的几何节点，复用坐标转换和地形绑定。 |

[地图对象 CMap](../Plot/Map/Map.h) 自身是 `ImplSceneGroup<IMap>` 的派生类，负责管理地图与图层。挂在图层上的位置、线和覆盖图走 `ImplMapSceneNode<T>` 分支。两类对象的帧职责不同。

判断一个节点能否使用公共绘制属性时，调用 `AsCommonSceneNode()`。[ICommonSceneNode](../Inc/Plot/SceneShape/ICommonSceneNode.h) 返回自身，地图位置等非公共节点返回空指针。

### 一条地图线如何绘制

从 [CPlotMap::PlotLine()](../LoadQmlMap/PlotMap.cpp) 可以跟到两个独立节点。地图层只需要认识 `IMapLine`，线宽、颜色和点集由 `GetDrawLine()` 返回的 `ILine` 管理。

[CSceneLine](../Plot/SceneShape/DrawShape/SceneLine.cpp) 为所有线宽生成相邻顶点，跳过连续重合点。地图线与三维线都使用这套几何和 `Line.glsl`。每个 [QtViewPort](../SceneCore/SceneGraph/QtViewPort.cpp) 在相机裁剪时通过 `InstallCameraUniform` 提供当前视口像素尺寸，避免多个视口覆盖共享状态里的宽高。着色器先裁近面再投影，在屏幕空间按像素扩展线段，对零长度投影和急转角限制扩展范围。虚线按段方向采样，发光按屏幕距离衰减。

1. **创建。** 示例调用 `PlotCreate::Node<IMapLine>(plot, "IMapLine")`。[MapShape 插件](../Plot/MapShape/MapShape.cpp) 创建外层对象，[CMapLine::PrepareDependencies()](../Plot/MapShape/DrawShape/MapLine.cpp) 通过同一场景的工厂请求 `ILine`。绘制依赖缺失时，创建返回空指针。
2. **绑定。** [ImplMapSceneGeometry](../Inc/Inner/ImplMapSceneGeometry.hpp) 通过 `BindDealPoint(this)` 将自己注册为内部几何的坐标转换器，保存这次登记，并把绘制节点挂到贴地节点下。
3. **提交。** 业务代码在 `ILine` 上调用 `AddPoint()`、`SetColor()` 和 `SetLineWidth()`，再把外层地图线加入 `IMapLayer`。图层登记返回的 ID 标识这次挂接。
4. **绘制。** 点集变化后，[ImplSceneGeometry](../Inc/Inner/ImplSceneGeometry.hpp) 使用该帧捕获的点集和转换器登记。地图转换器依据当前地图快照生成坐标，[CSceneLine](../Plot/SceneShape/DrawShape/SceneLine.cpp) 更新顶点和线型。
5. **换图与退役。** 换图时先隐藏旧投影，并请求几何重新计算。外层节点退役时只撤销自己的转换登记，保留后续绑定的转换器。两个业务节点均由工厂回收。

## 帧更新与线程边界

同一个属性有三个可观察的时刻。以线宽为例，调用 `SetLineWidth()` 后，业务接口保存新值，已开始的帧仍使用原快照，下一次节点回调才更新实际几何。多个节点可以在不同回调中接收变更，整个场景没有统一的原子提交时刻。

```mermaid
sequenceDiagram
    participant B as 业务线程
    participant N as 节点请求与变化标记
    participant Q as RenderQueue
    participant R as 渲染线程
    B->>N: 设置属性，标记变化
    N->>Q: NodeChanged() 经 SubMessage() 投递
    R->>Q: Dispatch() 取走本批登记
    R->>N: FrameCall() 锁内捕获快照
    N-->>R: 返回本批值，释放属性锁
    B->>N: 帧中再次设置属性
    N->>Q: 投递到下一批
    R->>R: 按原快照更新 OSG 节点
```

[QtRender](../SceneCore/SceneGraph/QtRender.cpp) 有两条更新路径。`SubMessage()` 将节点的帧回调登记到 [RenderQueue](../Inc/Inner/IRender.h)，多次投递同一登记可以合并。`AddUpdateOperation()` 向 OSG viewer 提交具体的挂接、移除或替换操作，不能用属性去重规则丢掉结构变更。

### 新增属性的步骤

1. 在接口的 setter 内持有 [ISceneNode](../Inc/SceneGraph/ISceneNode.h) 的 `m_propertyMutex`，更新请求值、设置变化标记并通知节点。对外查询返回独立快照。
2. 覆写 `CaptureFrameProperties()` 时先调用直接基类的同名方法，再取出本批属性和变化标记。此时已持有属性锁，避免再次调用会加锁的 getter、加载资源或派发外部回调。可参考 [CSceneLine 的线宽与线型](../Plot/SceneShape/DrawShape/SceneLine.h)。
3. 解锁后，在对应分支的扩展点消费本批快照。帧尾不要清空业务线程的待处理标记，否则回调期间收到的新值会丢失。
4. 在 [NodeFrame](Testing.md#回归覆盖) 增加能够观察实际 OSG 对象的断言。并发用例应验证本帧保持旧值、后续帧出现新值。

### 帧内顺序

- [公共节点](../Inc/Inner/ImplCommonSceneNode.hpp) 的 `FrameCall()` 为 `final`。先接收属性与能力快照、合并状态位和光照，再调用 `UpdateNodeFrame()`，最后处理点选、显隐、裁剪和实例状态。开启点选后需等帧处理完成再取 `PickID()`，关闭点选后反查立即停止匹配。
- [图形模板](../Inc/Inner/ImplSceneShape.hpp) 固定先执行 `UpdateSensorFrame()`，再按需更新颜色和几何。帧内用 `SetFrameState()` 合并已处理的变化，外部通过 `MergeStateSet()` 和 `RemoveStateSet()` 提交请求。
- [地图标绘模板](../Inc/Inner/ImplMapSceneNode.hpp) 有独立的 `final FrameCall()`。捕获属性后处理显隐、重新挂接、地形与瓦片，调用 `ApplyMapFrameProperties()`，最后按需更新视域状态。
- 场景结构、附着关系、能力对象的增删和销毁由所属线程管理。HUD、模型的专有属性仍需按各自实现判断能否跨线程设置。

## 生命周期与观察者

### 谁负责释放

| 持有形式 | 有效期与释放方式 |
| --- | --- |
| 工厂返回的 `ISceneNode*`、`IMapLine*` 等 | 调用方短时借用。长期持有未挂载节点时提前调用 `AsOsgSceneNode()->SetCanDelete(false)`，不再需要时恢复为 `true`。场景关闭后所有借用均失效。 |
| `GetLifetime()`、`osg::observer_ptr`、`QPointer` | 分别识别业务实例、OSG 对象和 Qt 对象的失效。业务弱标记不能替代对象持有或所属线程约束。需要临时使用 OSG 对象时，用 `lock()` 取得强引用。 |
| `osg::ref_ptr<T>` | 持有对应 OSG 资源。跨帧保存强引用，最后一个持有者释放后才具备销毁条件。 |
| 订阅或转换登记 | 表示一次具体绑定。相同地址重新订阅后，旧批次不能向新登记派发。外部转换器由调用方持有，销毁前用 `SetDealPoint(nullptr)` 解绑。可替换绑定使用 `BindDealPoint()` 和 `ClearDealPoint(登记)`。 |

### 从投递到退役

[QtRender](../SceneCore/SceneGraph/QtRender.cpp) 的每个实例持有一个 [RenderQueue](../Inc/Inner/IRender.h)。多个线程可以投递，只有渲染线程派发。每帧在同一把锁内取走待执行列表和去重索引，按首次投递顺序在锁外执行。帧内再次投递和持续回调都进入下一批，同一批只执行一次。`m_bCallOne` 控制回调是否只执行一次，地图持续刷新和 LOD 等待子节点时会继续入队。关闭后拒绝新投递，并跳过当前批次中尚未取得执行权的回调。

- 队列只持有回调登记。即使新节点复用了旧地址，旧登记也不能访问新节点。调用方在投递期间必须保证对象有效。自行管理的回调在派生对象析构前调用 `Retire()`，返回 `false` 表示仍有回调在执行，必须继续保活到后续检查返回 `true`。退役不可撤销。
- [节点工厂](../Plot/PlotManager/MapNodeFactory.cpp) 在所属线程创建、登记与销毁节点。定时检查和 `FreeNoUseSceneNode()` 走同一入口，其他线程的回收请求转交工厂线程。连续四次空闲后，第五次仍要复查 `CanDelete()`。重新挂载或禁止回收会清零计数。已退役且仍在执行的节点留到后续回收时释放。
- [场景关闭](../SceneCore/SceneGraph/QtSceneGraph.cpp) 先关闭回调队列，等待正在执行的帧结束并停止 OSG 绘制线程。先取消活动工具，再释放视口及 HUD。工厂对所有节点依次执行整批退役、解除关联、析构。此时主窗口、资源加载器和渲染器仍可用于清理。随后释放图形资源，退出并等待 Qt 渲染线程。非所属线程调用 `DeleteSceneGraph()` 成功只表示请求已入队。

### 退订与重入

[ObserverList](../Inc/Inner/ThreadSafety/ObserverList.h) 统一地图、窗口、视口、拾取、HUD 和节点附着的登记与派发。每次通知按登记顺序取快照，逐个确认资格并在锁外调用。新增订阅从后续通知开始生效。截图、眼点、视线和拾取结果在排队时保存订阅身份，旧结果不会送到同一地址上的新订阅。关闭后拒绝登记，跳过尚未开始的回调。

- 观察者由订阅方持有。销毁前须在发布者仍有效时退订，见 [LoadMap](../LoadMap/mainwindow.cpp)。从该列表的回调外退订会等待对应的在途回调结束，等待时不要持有回调需要的锁。回调内可退订自己或其他观察者，此时只撤销资格，须等正在执行的回调返回后再销毁相关对象。不要在回调栈内同步销毁发布者。
- [场景组](../Inc/Inner/Common/ImplSceneGroup.hpp) 只在初始化线程增删同场景成员。组光照按成员登记通知，已开灯的组会给新加入的公共子节点开启光照。并发或重入设置显隐和光照时，通知按最新请求收敛。
- [标签](../Plot/SceneShape/DrawShape/SceneLabel.cpp) 和宿主任一方退役时解除关联。位置节点替换目标时通过 OSG 弱引用解除旧挂载。

## 资源与渲染状态

每个场景用一个 [CResourceLod](../SceneCore/SceneGraph/ResourceLod.cpp) 管理模型、文件与内存图片、纹理、字体、图片几何模板和渲染状态。场景初始化时通过 `InitPath()` 设置数据根目录，运行中保持不变。`GetPath()` 返回借用的引用。

### 共享与隔离

- [视域组](../Inc/Inner/Common/ImplSceneVisualGroup.hpp) 独立持有深度纹理、投影与视图矩阵、可见与遮挡颜色及近远平面参数。资源缓存按状态位共享基础 `StateSet`，使用方不得向共享对象写入实例参数。[节点模板](../Inc/Inner/ImplSceneNode.hpp) 在帧开始时确定使用哪个组，按需复制基础状态、隔离用户数据，写入该组的纹理单元 1 和 uniform。节点改变光照或透明度时仍使用当前组的参数。普通节点继续共享基础状态，状态位为零时允许没有 `StateSet`。
- 视域组的深度相机在 `PRE_RENDER` 阶段使用本组的近远平面写入线性深度，即使遮挡物同时属于其他组也保持该组的投影。`Visual.glsl` 以最近邻采样 32 位浮点深度，按投影纹素和接收面斜率补偿差异。当前显示相机到视域相机的变换先用双精度合成，再上传到 GPU，避免在地心坐标下用单精度先平移数百万米再相减。变换由组在同帧、同一渲染阶段的绑定节点间共享，解绑只撤销自身的裁剪回调。视锥内默认可见为绿、遮挡为红，保留材质亮度与透明度，视锥外保留原色。
- 同一节点可加入多个视域组。着色器使用最后加入的组，移除该组后恢复上一个仍绑定的组。移除非当前组不改变当前显示。最后一个组解除绑定或销毁后，节点在下一帧恢复原有状态，保留图层挂接和点选。公共节点的 `StateSet()` 查询包含当前请求的视域位，独立请求的状态位不因解绑而丢失。
- [几何节点](../Inc/Inner/ImplSceneGeometry.hpp) 将点集和同一批转换登记交给渲染线程，解锁后调用 `DealPoint::Conversion()`。顶点、法线和多面体顶面使用同一批点。
- 通过 `ICommonSceneNode::GetOrCreateAbility()` 获取闪烁或平整能力。组合请求创建并复用全部受支持的能力，返回数值最小的一项。没有支持项时返回空。`RemoveAbility()` 按位移除，至少移除一项才返回 `true`。对象由节点持有，返回指针供借用，调用方须在移除能力或退役节点前结束使用。移除后可在同一帧重新创建，旧对象由帧入口或退役流程释放。
- [闪烁](../OsgExtern/FlashAbility.cpp) 支持最高 60 Hz，频率小于等于 0 时保持着色。`GetFlashColor()` 按值返回颜色快照。[平整](../OsgExtern/FlatAbility.cpp) 支持 10 个区域，满时再添加返回 `-1`，删除后可重用索引。参数变化由能力锁保护，解锁后通知节点。渲染帧仅在能力变化时更新快照，能力位与手工状态位分别维护。视域、能力和脉冲在同一份实例 `StateSet` 上合并，避免改写缓存原型和其他节点的 uniform。
- [闪烁组](../Inc/Inner/Common/ImplSceneFlashGroup.hpp) 通过组的 `FLASH_DRAW_STATE` 和实例 uniform 控制闪烁。默认红色、1 Hz，组频率接受大于 0 且小于 30 Hz 的值。关闭只撤销组贡献，保留手工位、节点显式能力和其他组的效果。
- [传感器模板](../Inc/Inner/ImplSceneSensor.hpp) 在启用 `UNIFORM_MOTION` 时按实例写入脉冲起始时间、步长 `1 / Count()`、间隔 `1 / Freq()` 和方向 `IsOut()`。数量和频率默认为 10 和 1，传入 0 时分别保留上次有效值。修改参数不重启脉冲。`SetShowBack(false)` 只给当前传感器的面分支启用背面剔除。点选由外层变换节点控制，内部几何允许遍历。

### 图片、截图与模型

- [内部加载接口](../Inc/Inner/ILoadResource.h) 按值返回 `osg::ref_ptr<T>`。调用方用 `auto` 或对应强引用接收，跨帧使用时保留强引用。传给会接管引用的 OSG 接口时可使用 `.get()`。节点工厂回收时调用 `ClearNoUse()`，依次清理闲置模板、纹理、源图等资源。外部仍持有的资源继续有效。
- 文件图片按实际加载路径和缩放尺寸缓存。[内存图片](../SceneCore/SceneGraph/ResourceLoadExtern.cpp) 由 OSG 独立持有像素，按最终行序计算摘要，再核对尺寸、格式和逐行内容。同名异图、匿名异图和不同翻转结果可正确区分。`FindQImageKey()` 仅用于标识来源。
- [RGBAData](../Inc/SceneGraph/SceneType.h) 独占 `new[]` 分配的紧密 RGBA8 缓冲。复制时深拷贝，移动时转移所有权。旧调用方可将 `unDataSize` 留为 0，此时须保证实际缓冲至少有 `宽 × 高 × 4` 字节。显式长度必须与该值相等。空指针、零尺寸、溢出和长度不符的数据会被拒绝。翻转时按相反行序复制，源缓冲保持不变。
- [CSceneImage](../Plot/SceneShape/DrawShape/SceneImage.cpp) 每帧只消费最后一次设置的文件、`QImage` 或 RGBA 数据。加载失败保留上一张有效图片，允许同路径重试。实例独立设置颜色、大小、可见性和拾取信息。`SceneShape.pro` 使用 `CONFIG -= qt`，所以 `SetQImage()` 由 SceneCore 在调用期间完成像素复制，节点只保存模板强引用。
- [视口截图](../SceneCore/SceneGraph/QtViewPort.cpp) 在跨线程投递前复制像素，每个视口单独控制捕获间隔。观察者收到的指针仅在回调期间有效，需要留存时复制 `RGBAData`。同帧内多次调用 `BeginCapture()` 和 `EndCapture()` 只执行最后一次意图，回调由渲染帧装卸。
- 非 `.earth` 模型通过代理加载。代理弱引用场景的模型缓存与当前请求，只有仍然匹配的代理才能发布加载结果。刷新、清理或场景销毁后，旧代理的回调不会改写新结果。`.earth` 同步加载，同路径并发读取合并。缓存只弱引用原始根，读取地图和清理闲置资源时回收过期索引。生效地图、有效候选和待回收地图各自持有原始根，以便复用包含 `MapNode` 的包装节点。

## 地图与视口

每个场景的 [CMap](../Plot/Map/Map.cpp) 管理自己的生效地图和待切换地图。`ISceneGraph::GetType()` 表示创建场景时的配置，`IMap::GetMapType()` 返回已生效的地图类型。内部代码通过 [ReadMapState](../Inc/Inner/OsgExtern/IOsgMapSceneNode.h) 一次读取地图类型、自转和视角锁定状态，并取得地图节点、空间参考系与地形的强引用。用户地图保留 `MAP_USER`，用 `node.valid()` 区分是否已加载，再用 `Is3D()` 判断实际维度。

### 切图与图层

- 默认地图在场景初始化时校验，加载失败则场景创建失败。用户地图场景允许先创建图层和节点，首张地图生效时再挂接。
- 在场景所属线程调用 `ChangeMapType()` 切换默认地图，用户地图模式用 `LoadUserMap()` 替换。`LoadUserMap()` 返回 `true` 表示已同步校验并受理。有回收余量时在下一渲染帧提交最后一个有效请求，同帧切回原图会取消待切换请求。加载失败保留原图和已有的有效请求，文件修复后可按原路径重试。
- 切图时迁移业务图层。`SetEarthSelfRotate()` 和 `SetLockView()` 由 `CMap` 在下一帧与地图请求一起生效。二维地图保持正交投影，自转请求保留到进入三维时生效。渲染线程在完成图层迁移和视口模式同步后调用 `MapTypeChanged()`，取消、加载失败或仅变更模式不发送切图通知。观察者如需操作 UI 或创建业务节点，应投递回所属线程。
- `UpdateDate()`、`SetNightColor()`、`SetShowAtmosphere()` 按同一批请求交给地图渲染帧。二维期间保留未应用的三维属性，首次进入三维时优先采用已显式设置的日期。`SetViewPos()` 只替换主视口视点的位置，保留角度和距离。

- 在所属线程调用 `CreateLayer()` 和 `RemoveLayer()`，地图在帧内统一挂接和移除业务图层。若 `AddLayer` 回调移除了刚创建的图层，即使已同名重建，原调用也返回空。卫星按图层实例解绑，原图层被删除后不会操作同名替代图层。图层只登记成功挂接的同场景节点，跨场景添加返回 0，重复添加返回原 ID。地图文件内的图层和 `addExternMapLayerLoadPath()` 载入的数据源归各自地图所有，不随业务图层迁移。
- `SetLayerVisible(name)` 切换最新请求值，`SetLayerVisible(name, visible)` 指定目标值。业务图层优先，与 `IMapLayer::SetVisible()`、`IsVisible()` 共用请求值，下一帧应用到模型层，切图时一起迁移。没有同名业务层时，操作当前地图中首个匹配的 `VisibleLayer`。外部请求按地图和图层实例合并，默认地图首帧挂载前的请求仍生效，地图或图层被替换后丢弃。空名称、无匹配或不支持显隐时无操作。
- [CMapLayer](../Plot/Map/MapLayer.cpp) 在挂接成功后向 [ImplMapSceneNode](../Inc/Inner/ImplMapSceneNode.hpp) 提交该次挂接的弱引用。节点在渲染帧内合并仍有效的请求，按当前快照刷新地形回调、地平线裁剪和坐标或几何。移除、清空或销毁图层会撤销对应请求，不影响同一节点在其他图层的有效挂接。原地重复添加不重新排队。
- 位置变换和覆盖网格只在帧中更新。[覆盖图](../Plot/MapShape/DrawShape/MapCoverImage.cpp) 显式设置端点颜色且 `dMin`、`dMax` 有限、`dMin < dMax` 时按数值插值，未配置时沿用原分段色带。
- 标绘、坐标转换和卫星显示读取同一场景的快照。卫星复用已有二维位置、轨道和三维模型，整星显隐同时约束两种显示。
- [卫星轨道](../Plot/SatelliteShow/SatelliteShow.cpp) 的全天显示和分段显示都由 `BuildOrbitLine` 生成三维折线。直接连接间隔较大的采样点会产生弦误差，多圈错开叠加时会形成周期性的宽窄变化。绘制时按相邻历元的实际秒差、位置和速度做三次 Hermite 插值，根据曲率变化控制细分。保留全部选中采样点和不同圈次的真实偏移，卫星定位和二维地轨沿用原数据。
- 每个区间最多细分成 64 段，每次生成折线最多补 65,536 个点。非递增时间、位置重合、速度缺失或不适合插值的区间直接连接原始点。零时长清空三维显示，重新指定时段可恢复轨迹。分段选择仍按原有首个时间步长计算，调用方应提供等间隔数据以准确截取时段。

### 视点与输入

- [QtRender](../SceneCore/SceneGraph/QtRender.cpp) 在渲染线程统一登记主窗口、子窗口和附加视口。新视口先绑定本场景根节点，再应用当前地图。等待图形上下文的视口也同步操作器和投影。同维换图按地图节点身份重新绑定，各视口分别保留地理视点和跟踪目标。跟踪地图节点时选择经过当前地图的父路径，切图后重新选择。退出自转后在场景更新结束时恢复一次地理视点。新设置的视点或回到默认视角的请求优先。销毁视口前先注销，共用上下文仍在使用时保留场景的图形资源。
- [QtViewPort](../SceneCore/SceneGraph/QtViewPort.cpp) 在所属线程接受 `SetTrackNode()`。跨场景或无效目标不会替换当前跟踪。渲染帧使用业务节点的弱生命周期标记和 OSG 弱引用，不延长工厂节点寿命。目标失效时 `GetTrackNode()` 返回空，下一帧恢复当前地图对应的操作器。主动取消请传 `nullptr`。`SetTrackViewPoint()` 仅提交请求，渲染帧负责设置操作器和发布当前跟踪视角。`GetTrackNode()` 返回的节点只可在所属线程短时借用。
- 视点、Home、跟踪角度、视口尺寸、投影、背景、立体显示、拖动及截图开关由各视口独立提交，渲染线程取走请求后才访问操作器和相机。`GetViewPort()`、`GetHomePoint()` 和 `GetViewPoint()` 按值返回。普通视点有待应用的请求时优先返回请求，否则返回最近发布的操作器值。普通模式下 `HomeViewPoint()` 可以回到之前设置的 Home。轨迹球读取的俯仰角与写入方向相反，读回时转换符号，角度换算使用双精度。仅调整尺寸也会更新投影。背景请求初值取自新相机的实际清屏色，避免第一次设置白色时被当作重复请求。
- [CMyEarthManipulator](../SceneCore/SceneGraph/MyEarthManipulator.cpp) 负责处理地形瓦片更新。osgEarth 3.x 的三维视点稳定后，当前地图中覆盖焦点的瓦片更新只执行已启用的地形避让。焦点和距离沿用操作器的实时值，包括手动平移后的结果。已解绑或来自其他地形的通知直接丢弃，二维、视点过渡和节点跟随仍走 SDK 原有流程。
- 鼠标移动、按下和双击在输入时记录原始像素、地图及订阅身份，仅合并相邻移动。地图与视口同步后，渲染线程逐条转换坐标并通知该批仍有效的订阅者。未绑定地图、地图已切换或转换失败的输入不派发。需要访问 Qt 界面的回调应投递到 GUI 线程。

### 地图回收

[CMap](../Plot/Map/Map.cpp) 在换图和关闭时从自有父组卸下地图并解绑业务层。直接清空 `MapNode` 内部子树会破坏 osgEarth 的图层解绑。osgEarth 3.3 的 REX 工作队列 `oe.rex.createchild` 在 viewer 停止后仍可能访问旧图，公开计数只反映整个队列。回收入口按地图实例去重保活，依次检查 `pending` 和 `running`，两者都为 0 后在锁外释放保活引用。繁忙时所有场景共用 `plot.map.retirement` 的一次待执行检查，按 4 到 100 毫秒退避，帧入口也可检查空闲。升级 SDK 时须重新核实队列名与计数语义。

每个场景最多保活 4 张等待回收的换出地图。达到上限后保留当前图，模式和图层继续更新，只保留最后一个有效候选，恢复容量后自动提交。关闭不等待瓦片任务，仍为当前图额外保活。其他场景持续加载可能延后实际释放和满额场景的换图。未挂载且被替换的候选无需等待清理缓存即可释放。业务方和 SDK 的额外强引用仍可能延长地图寿命。

## 插件契约

### 多场景与加载路径

[场景管理器](../SceneCore/SceneGraph/SceneGraphManager.cpp) 只登记初始化完成的场景。创建、查询、窗口操作和工具选择在所属线程执行。主窗口和子窗口均按实际归属查询，空值及未绑定对象返回空指针。场景只能删除自己的子窗口，失败时保留传入指针。每个场景通过 `QPointer` 弱关联一个 QML 条目，同一管理器下不能抢占其他场景的条目。传入空指针、重新绑定或销毁条目均会解除原关联。

[插件加载入口](../Inc/Inner/PluginLoader.h) 按 `GetExePath()` 定位主插件 `Plot` 和 `Tool`。主库或必需导出缺失时，场景创建返回空指针。每个场景的节点与工具工厂在首次登记时分别固定自己的绝对目录，不从 `PATH` 中借用同名插件。在 Windows 下，多个场景通过不同硬链接名加载同一 DLL 时，`QLibrary::fileName()` 可能返回先前加载过的别名，不能用它反查当前清单的文件。

- `MapPlugin/Plot/NodeFactory.dll` 和 `MapPlugin/Tool/ToolFactory.dll` 是文本清单。每行写接口名和不带后缀的库名，以空白分隔，例如 `IPointPick Pick`。库名可含英文字母、数字、下划线和短横线。跳过空行、注释及格式错误的行，同一接口映射到不同库时拒绝该接口。成功读取清单后，修改映射需重建场景。
- [节点工厂](../Plot/PlotManager/MapNodeFactory.cpp) 和 [工具选择器](../Tool/ToolSelector/ToolSelector.cpp) 按需检查 `QueryInterface` 与对应的创建导出。查询返回 `true` 时须包含所请求的接口，返回 `false` 时兼容旧插件的单接口约定。缺少库时不会缓存失败结果，恢复文件后可在原场景重试。已成功加载的库随进程保留，关闭单个场景不会卸载其他场景或待处理回调仍在使用的代码。

### 节点与工具的失败处理

- 节点插件应返回归当前场景所有的新实例。工厂检查场景、重复登记、OSG 接口是否属于同一完整对象，并在初始化后确认节点寿命、所属线程和实际根节点。登记成功后才能对外返回或按 ID 查找。本场景非法新实例走退役清理，其他场景和已登记对象仍归原持有者管理。
- [节点创建模板](../Inc/Plot/NodeCreate.h) 对节点和组的实际接口做类型检查，创建失败返回空指针。地图点、线、多边形和三维多边形通过 [地图几何模板](../Inc/Inner/ImplMapSceneGeometry.hpp) 在登记前检查同一场景的绘制依赖，初始化时直接绑定已检查的对象。缺少依赖时工厂不发布外层节点，调用方可在插件恢复后重新创建。已登记的内部节点由场景工厂管理，调用方无需释放。
- 三维地图需要有效的 `IEllipsoidSensor`。缺少它时，首次创建三维场景失败，切换中的场景则保留原图。卫星在登记前检查绘制、定位和组装结果，失败不保留新建的卫星图层。背景缺失时相机照常清除颜色和深度，单个行星缺少绘制依赖只跳过该行星。
- [行星模型](../Plot/SpaceBackGround/Solar/PlanetModel.cpp) 由父节点定位。屏幕尺寸低于 20 像素时使用局部原点的单个星点，达到阈值后使用椭球。行星相机有独立的近远裁剪面，点和球统一继承 `DONT_WRIT_DEPTH`，避免背景深度挡住后画的地球。[QtFBOWindow](../SceneCore/Window/QtFBOWindow.cpp) 在桌面兼容上下文初始化点精灵，核心模式和 OpenGL ES 不调用旧式 `GL_POINT_SPRITE` 开关。
- `ExternShape` 的圆、圆弧、矩形、扩展线、地标和示例标签缺少必需节点时，节点访问器返回空指针，设置操作可安全调用，编辑失败返回 `false`。地标图片可选，图片插件恢复后可在原地标上重试，位置和文字保持不变。两个示例只为可用的内容申请绘制图层，跳过不可用的独立图形。[QML 示例](../LoadQmlMap/PlotMap.cpp) 通过 `SDK_CONFIG *= OSG` 使用 `Path.pri` 的依赖路径。`ClearLayer()` 依据原地图、图层和节点身份，只移除本对象添加的内容，保留图层及其他对象的绘制。重复清空或同名图层替换均安全。
- `SelecteTool()` 在新工具初始化成功后才替换当前工具。缺少库、缺少导出、工厂返回空或初始化失败时，当前 ID 和事件处理器保持不变。替换、取消与关闭时先让旧拾取回调失效，再从视图解绑。取消前排队、取消后才送达的结果会被丢弃。
- 工具插件按 [IToolBase.h](../Tool/IToolBase.h) 实现三参数 `CreateTool(ISceneGraph*, CToolSelector*, const std::string&)`，返回 `IToolBase*`。旧二参数插件须重新编译。Analysis、Measure 和独立工程 Sound 的工厂仍返回空指针，未启用新工具功能。

### 接口迁移

使用公共节点、地图、视口、图片、能力、资源加载或 Qt Quick 相关头文件时，程序与插件应和核心库一起重新编译。迁移旧插件时，逐项检查以下变化。

- **节点模板**　保留原有 `SetXXX()` 调用。将旧的 `FrameCall()` 覆写迁移到[对应扩展点](#如何选择基类)，避免直接访问旧绘制字段。`StateSet()`、`GetPoint()`、`Color()`、`GeoPos()` 和部分图片、文字、组属性查询按值返回。
- **内部节点与资源**　直接实现 [IOsgSceneNode](../Inc/Inner/IOsgSceneNode.h) 时补齐视域绑定和解绑接口。继承 `ImplSceneNode<T>` 可复用模板实现。资源加载返回值使用 `osg::ref_ptr<T>` 接收。
- **视口与地图**　外部 [IViewPort](../Inc/SceneGraph/IViewPort.h) 实现需覆写跟踪接口和按值返回的视点查询。自定义 [IMap](../Inc/Plot/Map/IMap.h) 实现需提供双参数显隐重载。依赖旧全局地图表的插件应改用 `ReadMapState()`。

## Qt Quick

[QtOsgItem](../Inc/Qml/QtOsgItem.h) 创建的场景在条目存活期间保留。[QtOsgRenderer](../SceneCore/Window/Qml/QtOsgRenderer.cpp) 释放时只注销自己的渲染登记，重建沿用原场景、业务节点和拾取 ID。条目销毁时先解除绑定，再由管理器在所属线程回收场景。显式删除场景会先使条目和渲染器的访问失效。若场景已转绑到其他存活条目，原条目销毁时保留该场景，由管理器负责回收。

[QtSceneGraph](../SceneCore/SceneGraph/QtSceneGraph.cpp) 管理当前绑定和渲染器序号。条目仅在当前渲染器就绪后转发输入、启动唯一的刷新定时器，旧就绪通知和旧纹理不会交给后继渲染器。[QtRender](../SceneCore/SceneGraph/QtRender.cpp) 在原上下文仍有效且属于同一共享组时复用它。跨组时先在渲染线程验证新上下文，再于帧间释放当前窗口的图形资源，更新 OSG 上下文 ID。有效 FBO 上准备失败时保留场景。每次绑定或重建最多自动重试 6 次，间隔从 25 毫秒倍增至 800 毫秒。一次只保留一个延迟请求，就绪、重建、解绑或销毁后旧请求失效。耗尽次数后停止自动重试，后续外部刷新或重建仍可恢复。

## 已知边界

- 直接调用 `IMap::ConvertCoord()` 仍会同步读取相机、视口和场景树。渲染期间应在渲染线程调用。[LoadMap 示例](../LoadMap/mainwindow.cpp) 的 `on_action_triggered()` 仍在 GUI 线程直接调用，后续需将这条查询迁移到渲染线程并异步回传结果。
- 开启 `NEED_VR` 时，`ShowOnVR()` 和 `ShutDownVR()` 仍直接修改帧内读取的设备状态，后续需统一由渲染线程管理设备启停及释放。
- osgEarth 的 REX 计数覆盖整个工作队列，跨场景繁忙时换图可能延后，详见[地图回收](#地图回收)。
- 部分接口仍暴露 OSG 类型。视域纹理、点选 ID、能力参数等需要按实例隔离，合并渲染状态时须保留这些差异。

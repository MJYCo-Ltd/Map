# Map

本项目使用QT5+基于osg和osgearth封装的渲染平台

![avatar](LoadMap/LoadMap.png)

主要工作：

* 对Qt和OSG的OpenGL状态进行了分离
* 分离渲染线程和Qt的界面主线程，使得渲染不影响主界面的流畅性
* 真实的恒星位置、星座、星区，显示
* 屏幕显示
* 点、线、面、体的绘制
* 灵活视点控制
* 一键二、三维切换
* 模型点选的统一控制
* 统一状态，减少渲染时的状态切换

依赖库:

* [window依赖的第三方库下载地址](https://github.com/MJYCo-Ltd/VersionMath_Map_Depend "依赖库和数据")
* 本工程的矩阵运算、空间目标运算算法依赖于[VersionMath](https://github.com/MJYCo-Ltd/VersionMath "算法")

不足:

* 没有对OSG的状态进行彻底的合并
* 代码封装不彻底，暴露过多的OSG的机制

## 公共场景节点的帧更新

`QtRender` 通过 `RenderCall::FrameCall()` 调度节点。[ImplCommonSceneNode](Inc/Inner/ImplCommonSceneNode.hpp) 保留 `final` 帧入口。每个节点在自己的回调开始时捕获一次属性和能力快照，随后合并状态位和光照、执行派生更新、处理点选与显隐裁剪，最后按需合并实例参数并应用 `StateSet`。

* [ISceneNode](Inc/SceneGraph/ISceneNode.h) 为每个节点提供一把属性锁。接口在锁内更新请求值和变化标记。普通属性查询立即反映请求值，OSG 掩码、裁剪、颜色、几何和着色器在该节点下一次帧回调中生效。`PickID()` 返回实际登记的 ID，开启点选后应等帧处理完成再读。节点之间没有全场景同步提交保证。
* [公共节点接口](Inc/Plot/SceneShape/ICommonSceneNode.h) 的 `AsCommonSceneNode()` 返回自身，地图位置等非公共节点仍返回空指针。[节点工厂](Plot/PlotManager/MapNodeFactory.cpp) 在所属场景内反查已就绪且未退役的节点，在同一把属性锁下核对点选开关与非零 ID。关闭点选后立即停止匹配原 ID。[场景组](Inc/Inner/Common/ImplSceneGroup.hpp) 要求在节点的初始化线程增删同场景成员，拒绝自环和祖先环，允许多父组。组光照按成员登记派发，回调中移除再添加会得到新身份。并发或重入修改会按最新请求继续通知，已开灯的组也会对新成员开启光照。
* 派生模板需要交接属性时，覆写 `CaptureFrameProperties()` 并先调用直接基类的同名方法。调用方已持有 `m_propertyMutex`，此处只提取本批值与标记，避免调用会再次加锁的公开查询、资源加载或外部回调。帧内只读取本批快照，不能在帧尾清除业务侧的新标记。回调中再次设置属性会排到下一批。
* [ImplSceneGeometry](Inc/Inner/ImplSceneGeometry.hpp) 将点集和该批转换器的登记一起交给渲染线程。顶点、法线和多面体顶面使用同一批点，`DealPoint::Conversion()` 在解锁后执行。外部转换器由调用方持有，销毁前须用 `SetDealPoint(nullptr)` 解绑。允许替换的绑定用 `BindDealPoint()` 保存登记，再用 `ClearDealPoint(登记)` 精确撤销。[地图几何模板](Inc/Inner/ImplMapSceneGeometry.hpp) 退役时只撤销自己的登记，仍存活的内部几何可以继续使用后来绑定的转换器。

* 图片、文字、组及地图通过 `UpdateNodeFrame()` 实现专有逻辑。派生类无需调用父类帧函数。地图持续刷新和 LOD 等待子节点仍由 `m_bCallOne` 控制。
* [ImplSceneShape](Inc/Inner/ImplSceneShape.hpp) 固定先执行 `UpdateSensorFrame()`，再按需更新颜色和几何。帧内的特效、透明和光照通过 `SetFrameState()` 合并，避免为本帧已处理的变化再次排队。外部修改使用 `MergeStateSet()` 和 `RemoveStateSet()`。
* [ImplSceneNode](Inc/Inner/ImplSceneNode.hpp) 统一负责初始化、挂接、更新通知和可见掩码。图片实例共享原图和几何模板，各自持有顶点数组、颜色和点选状态。传感器由外层变换节点控制点选，内部几何允许遍历。
* [传感器模板](Inc/Inner/ImplSceneSensor.hpp) 在启用 `UNIFORM_MOTION` 时按实例写入脉冲起始时间、步长 `1 / Count()`、间隔 `1 / Freq()` 和方向 `IsOut()`。数量和频率默认为 10 和 1，传入 0 时分别保留上次有效值。修改参数不重启脉冲。`SetShowBack(false)` 只给当前传感器的面分支启用背面剔除。
* 通过 `ICommonSceneNode::GetOrCreateAbility()` 获取闪烁或平整能力。组合请求创建并复用全部受支持的能力，返回数值最小的一项。没有支持项时返回空。`RemoveAbility()` 按位移除，至少移除一项才返回 `true`。对象由节点持有，返回指针供借用，调用方须在移除能力或退役节点前结束使用。移除后可在同一帧重新创建，旧对象由帧入口或退役流程释放。
* [闪烁](OsgExtern/FlashAbility.cpp) 支持最高 60 Hz，频率小于等于 0 时保持着色。`GetFlashColor()` 按值返回颜色快照。[平整](OsgExtern/FlatAbility.cpp) 支持 10 个区域，满时再添加返回 `-1`，删除后可重用索引。参数变化由能力锁保护，解锁后通知节点。渲染帧仅在能力变化时更新快照，能力位与手工状态位分别维护。视域、能力和脉冲在同一份实例 `StateSet` 上合并，避免改写缓存原型和其他节点的 uniform。
* [闪烁组](Inc/Inner/Common/ImplSceneFlashGroup.hpp) 通过组的 `FLASH_DRAW_STATE` 和实例 uniform 控制闪烁。默认红色、1 Hz，组频率接受大于 0 且小于 30 Hz 的值。关闭只撤销组贡献，保留手工位、节点显式能力和其他组的效果。

外部插件若继承这些实现模板，需迁移旧的 `FrameCall()` 覆写以及直接访问旧绘制字段的代码，和核心库一起重新编译。原有 `SetXXX()` 调用方式保留。`StateSet()`、`GetPoint()`、`Color()` 及部分图片、文字、组属性查询改为按值返回。自定义实现需同步修改覆写签名，状态位通过合并和移除接口变更。 [IOsgSceneNode](Inc/Inner/IOsgSceneNode.h) 新增视域绑定和解绑的纯虚接口。使用 `ImplSceneNode<T>` 的插件可继承模板实现，直接实现该内部接口的插件需补齐这两个方法并重新编译。

以上交接覆盖公共显隐、点选、光照、裁剪、状态位，以及图形、传感器、图片、文字、闪烁、平整和各组已接入的绘制属性。场景结构、附着关系、能力对象的增删及销毁仍由所属线程管理。地图标绘的交接范围见下文。HUD 和模型的专有属性仍需遵守各自的线程约束。

## 渲染队列与节点生命周期

[QtRender](SceneCore/SceneGraph/QtRender.cpp) 每个实例持有一个 [RenderQueue](Inc/Inner/IRender.h)。多个线程可以投递，只有渲染线程派发。每帧在同一把锁内取走待执行列表和去重索引，按首次投递顺序在锁外执行。帧内再次投递和持续回调都进入下一批，同一批只执行一次。关闭后拒绝新投递，并跳过当前批次中尚未取得执行权的回调。

* 队列只持有回调登记。即使新节点复用了旧地址，旧登记也不能访问新节点。调用方在投递期间必须保证对象有效。自行管理的回调在派生对象析构前调用 `Retire()`，返回 `false` 表示仍有回调在执行，必须继续保活到后续检查返回 `true`。退役不可撤销。
* [节点工厂](Plot/PlotManager/MapNodeFactory.cpp) 在所属线程创建、登记与销毁节点。定时检查和 `FreeNoUseSceneNode()` 走同一入口，其他线程的回收请求转交工厂线程。连续四次空闲后，第五次仍要复查 `CanDelete()`。重新挂载或禁止回收会清零计数。已退役且仍在执行的节点留到后续回收时释放。
* 工厂返回的节点指针供调用方借用。业务层长期持有未挂载节点时，需提前调用 `AsOsgSceneNode()->SetCanDelete(false)`，不再需要时恢复为 `true`。禁止跨场景关闭保留这些指针。允许并发更新的属性及生效时机见上节。
* [场景关闭](SceneCore/SceneGraph/QtSceneGraph.cpp) 先关闭回调队列，等待正在执行的帧结束并停止 OSG 绘制线程。先取消活动工具，再释放视口及 HUD。工厂对所有节点依次执行整批退役、解除关联、析构。此时主窗口、资源加载器和渲染器仍可用于清理。随后释放图形资源，退出并等待 Qt 渲染线程。非所属线程调用 `DeleteSceneGraph()` 成功只表示请求已入队。

### 观察者与关联对象

[ObserverList](Inc/Inner/ThreadSafety/ObserverList.h) 统一地图、窗口、视口、拾取、HUD 和节点附着的登记与派发。每次通知按登记顺序取快照，逐个确认资格并在锁外调用。新增订阅从后续通知开始生效。截图、眼点、视线和拾取结果在排队时保存订阅身份，旧结果不会送到同一地址上的新订阅。关闭后拒绝登记，跳过尚未开始的回调。

* 观察者由订阅方持有。销毁前须在发布者仍有效时退订，见 [LoadMap](LoadMap/mainwindow.cpp)。从该列表的回调外退订会等待对应的在途回调结束，等待时不要持有回调需要的锁。回调内可退订自己或其他观察者，此时只撤销资格，须等正在执行的回调返回后再销毁相关对象。不要在回调栈内同步销毁发布者。
* [QtViewPort](SceneCore/SceneGraph/QtViewPort.cpp) 在所属线程接受 `SetTrackNode()`。跨场景或无效目标不会替换当前跟踪。渲染帧使用业务节点的弱生命周期标记和 OSG 弱引用，不延长工厂节点寿命。目标失效时 `GetTrackNode()` 返回空，下一帧恢复当前地图对应的操作器。主动取消请传 `nullptr`。`SetTrackViewPoint()` 仅提交请求，渲染帧负责设置操作器和发布当前跟踪视角。`GetTrackNode()` 返回的节点只可在所属线程短时借用。
* 视点、Home、跟踪角度、视口尺寸、投影、背景、立体显示、拖动及截图开关由各视口独立提交，渲染线程取走请求后才访问操作器和相机。`GetViewPort()`、`GetHomePoint()` 和 `GetViewPoint()` 按值返回。普通视点有待应用的请求时优先返回请求，否则返回最近发布的操作器值。普通模式下 `HomeViewPoint()` 可以回到之前设置的 Home。轨迹球读取的俯仰角与写入方向相反，读回时转换符号，角度换算使用双精度。仅调整尺寸也会更新投影。背景请求初值取自新相机的实际清屏色，避免第一次设置白色时被当作重复请求。
* 标签和宿主任一方先退役都会解除关联。位置节点替换旧目标时通过 OSG 弱引用解除旧挂载。`GetLifetime()` 只用于辨别原实例，不能替代业务对象的持有和所属线程约束。
* `IViewPort` 的跟踪接口改为纯虚方法，外部视口实现需同步覆写并迁移按值返回的查询接口。节点、组、图层、视口及相关模板的布局已改变，使用这些头文件的程序与插件须一起重新编译。

## 资源缓存与内存所有权

每个场景用一个 [CResourceLod](SceneCore/SceneGraph/ResourceLod.cpp) 管理模型、文件与内存图片、纹理、字体、图片几何模板和渲染状态。场景初始化时通过 `InitPath()` 设置数据根目录，运行中保持不变。`GetPath()` 返回借用的引用。

* [视域组](Inc/Inner/Common/ImplSceneVisualGroup.hpp) 独立持有深度纹理、投影与视图矩阵、可见与遮挡颜色及近远平面参数。资源缓存按状态位共享基础 `StateSet`，使用方不得向共享对象写入实例参数。[节点模板](Inc/Inner/ImplSceneNode.hpp) 在帧开始时确定使用哪个组，按需浅拷贝基础状态并写入该组的纹理单元 1 和 uniform。节点改变光照或透明度时仍使用当前组的参数。普通节点继续共享基础状态，状态位为零时允许没有 `StateSet`。
* 同一节点可加入多个视域组。着色器使用最后加入的组，移除该组后恢复上一个仍绑定的组。移除非当前组不改变当前显示。最后一个组解除绑定或销毁后，节点在下一帧恢复原有状态，保留图层挂接和点选。公共节点的 `StateSet()` 查询包含当前请求的视域位，独立请求的状态位不因解绑而丢失。

* [内部加载接口](Inc/Inner/ILoadResource.h) 按值返回 `osg::ref_ptr<T>`。调用方用 `auto` 或对应强引用接收，跨帧使用时保留强引用。传给会接管引用的 OSG 接口时可使用 `.get()`。节点工厂回收时调用 `ClearNoUse()`，依次清理闲置模板、纹理、源图等资源。外部仍持有的资源继续有效。
* 文件图片按实际加载路径和缩放尺寸缓存。[内存图片](SceneCore/SceneGraph/ResourceLoadExtern.cpp) 由 OSG 独立持有像素，按最终行序计算摘要，再核对尺寸、格式和逐行内容。同名异图、匿名异图和不同翻转结果可正确区分。`FindQImageKey()` 仅用于标识来源。
* [RGBAData](Inc/SceneGraph/SceneType.h) 独占 `new[]` 分配的紧密 RGBA8 缓冲。复制时深拷贝，移动时转移所有权。旧调用方可将 `unDataSize` 留为 0，此时须保证实际缓冲至少有 `宽 × 高 × 4` 字节。显式长度必须与该值相等。空指针、零尺寸、溢出和长度不符的数据会被拒绝。翻转时按相反行序复制，源缓冲保持不变。
* [CSceneImage](Plot/SceneShape/DrawShape/SceneImage.cpp) 每帧只消费最后一次设置的文件、`QImage` 或 RGBA 数据。加载失败保留上一张有效图片，允许同路径重试。实例独立设置颜色、大小、可见性和拾取信息。`SceneShape.pro` 使用 `CONFIG -= qt`，所以 `SetQImage()` 由 SceneCore 在调用期间完成像素复制，节点只保存模板强引用。
* [视口截图](SceneCore/SceneGraph/QtViewPort.cpp) 在跨线程投递前复制像素，每个视口单独控制捕获间隔。观察者收到的指针仅在回调期间有效，需要留存时复制 `RGBAData`。 同帧内多次调用 `BeginCapture()` 和 `EndCapture()` 只执行最后一次意图，回调由渲染帧装卸。
* 非 `.earth` 模型通过代理加载。代理弱引用场景的模型缓存与当前请求，只有仍然匹配的代理才能发布加载结果。刷新、清理或场景销毁后，旧代理的回调不会改写新结果。`.earth` 同步加载，同路径并发读取合并。缓存只弱引用原始根，读取地图和清理闲置资源时回收过期索引。生效地图、有效候选和待回收地图各自持有原始根，以便复用包含 `MapNode` 的包装节点。

`IPlot`、`IImage` 和视口截图的调用方式保持不变。内部加载接口返回类型和图片类布局有变动，相关插件须与场景核心一起重新编译。

## 地图状态与二三维切换

每个场景的 [CMap](Plot/Map/Map.cpp) 管理自己的生效地图和待切换地图。`ISceneGraph::GetType()` 表示创建场景时的配置，`IMap::GetMapType()` 返回已生效的地图类型。内部代码通过 [ReadMapState](Inc/Inner/OsgExtern/IOsgMapSceneNode.h) 一次读取地图类型、自转和视角锁定状态，并取得地图节点、空间参考系与地形的强引用。用户地图保留 `MAP_USER`，用 `node.valid()` 区分是否已加载，再用 `Is3D()` 判断实际维度。

* 默认地图在场景初始化时校验，加载失败则场景创建失败。用户地图场景允许先创建图层和节点，首张地图生效时再挂接。
* 在场景所属线程调用 `ChangeMapType()` 切换默认地图，用户地图模式用 `LoadUserMap()` 替换。`LoadUserMap()` 返回 `true` 表示已同步校验并受理。有回收余量时在下一渲染帧提交最后一个有效请求，同帧切回原图会取消待切换请求。加载失败保留原图和已有的有效请求，文件修复后可按原路径重试。
* 切图时迁移业务图层。`SetEarthSelfRotate()` 和 `SetLockView()` 由 `CMap` 在下一帧与地图请求一起生效。二维地图保持正交投影，自转请求保留到进入三维时生效。渲染线程在完成图层迁移和视口模式同步后调用 `MapTypeChanged()`，取消、加载失败或仅变更模式不发送切图通知。观察者如需操作 UI 或创建业务节点，应投递回所属线程。
* `UpdateDate()`、`SetNightColor()`、`SetShowAtmosphere()` 按同一批请求交给地图渲染帧。二维期间保留未应用的三维属性，首次进入三维时优先采用已显式设置的日期。`SetViewPos()` 只替换主视口视点的位置，保留角度和距离。
* 鼠标移动、按下和双击在输入时记录原始像素、地图及订阅身份，仅合并相邻移动。地图与视口同步后，渲染线程逐条转换坐标并通知该批仍有效的订阅者。未绑定地图、地图已切换或转换失败的输入不派发。需要访问 Qt 界面的回调应投递到 GUI 线程。
* 直接调用 `IMap::ConvertCoord()` 仍会同步读取相机、视口和场景树。渲染期间应在渲染线程调用。[LoadMap 示例](LoadMap/mainwindow.cpp) 的 `on_action_triggered()` 仍在 GUI 线程直接调用，后续需将这条查询迁移到渲染线程并异步回传结果。
* [QtRender](SceneCore/SceneGraph/QtRender.cpp) 在渲染线程统一登记主窗口、子窗口和附加视口。新视口先绑定本场景根节点，再应用当前地图。等待图形上下文的视口也同步操作器和投影。同维换图按地图节点身份重新绑定，各视口分别保留地理视点和跟踪目标。跟踪地图节点时选择经过当前地图的父路径，切图后重新选择。退出自转后在场景更新结束时恢复一次地理视点。新设置的视点或回到默认视角的请求优先。销毁视口前先注销，共用上下文仍在使用时保留场景的图形资源。
* [CMyEarthManipulator](SceneCore/SceneGraph/MyEarthManipulator.cpp) 负责处理地形瓦片更新。osgEarth 3.x 的三维视点稳定后，当前地图中覆盖焦点的瓦片更新只执行已启用的地形避让。焦点和距离沿用操作器的实时值，包括手动平移后的结果。已解绑或来自其他地形的通知直接丢弃，二维、视点过渡和节点跟随仍走 SDK 原有流程。
* 在所属线程调用 `CreateLayer()` 和 `RemoveLayer()`，地图在帧内统一挂接和移除业务图层。若 `AddLayer` 回调移除了刚创建的图层，即使已同名重建，原调用也返回空。卫星按图层实例解绑，原图层被删除后不会操作同名替代图层。图层只登记成功挂接的同场景节点，跨场景添加返回 0，重复添加返回原 ID。地图文件内的图层和 `addExternMapLayerLoadPath()` 载入的数据源归各自地图所有，不随业务图层迁移。
* `SetLayerVisible(name)` 切换最新请求值，`SetLayerVisible(name, visible)` 指定目标值。业务图层优先，与 `IMapLayer::SetVisible()`、`IsVisible()` 共用请求值，下一帧应用到模型层，切图时一起迁移。没有同名业务层时，操作当前地图中首个匹配的 `VisibleLayer`。外部请求按地图和图层实例合并，默认地图首帧挂载前的请求仍生效，地图或图层被替换后丢弃。空名称、无匹配或不支持显隐时无操作。
* [CMapLayer](Plot/Map/MapLayer.cpp) 在挂接成功后向 [ImplMapSceneNode](Inc/Inner/ImplMapSceneNode.hpp) 提交该次挂接的弱引用。节点在渲染帧内合并仍有效的请求，按当前快照刷新地形回调、地平线裁剪和坐标或几何。移除、清空或销毁图层会撤销对应请求，不影响同一节点在其他图层的有效挂接。原地重复添加不重新排队。
* 地图节点保留 `ImplMapSceneNode<T>`，由统一的 `FrameCall()` 提取地形模式、位置和专有属性，随后在锁外处理地形、瓦片并调用 `ApplyMapFrameProperties()`。派生类通过 `CaptureFrameProperties()` 扩展快照。`GeoPos()` 按值返回。位置变换及覆盖网格只在帧中更新。显式设置覆盖图颜色且 `dMin < dMax` 时按数值在端点间插值，未配置时沿用原分段色带。
* 标绘、坐标转换和卫星显示读取同一场景的快照。卫星复用已有二维位置、轨道和三维模型，整星显隐同时约束两种显示。依赖旧全局地图表的插件须改用快照。`IMap`、`INodeAbility`、`IFlashAbility`、公共节点模板、`OsgMapState`、`IOsgMapSceneNode`、`IRender` 和地图节点模板的接口或布局有变化，使用这些接口的程序和插件须随核心库重新编译。自定义 `IMap` 实现须提供双参数显隐重载。

[CMap](Plot/Map/Map.cpp) 在换图和关闭时从自有父组卸下地图并解绑业务层。直接清空 `MapNode` 内部子树会破坏 osgEarth 的图层解绑。osgEarth 3.3 的 REX 工作队列 `oe.rex.createchild` 在 viewer 停止后仍可能访问旧图，公开计数只反映整个队列。回收入口按地图实例去重保活，依次检查 `pending` 和 `running`，两者都为 0 后在锁外释放保活引用。繁忙时所有场景共用 `plot.map.retirement` 的一次待执行检查，按 4 到 100 毫秒退避，帧入口也可检查空闲。升级 SDK 时须重新核实队列名与计数语义。

每个场景最多保活 4 张等待回收的换出地图。达到上限后保留当前图，模式和图层继续更新，只保留最后一个有效候选，恢复容量后自动提交。关闭不等待瓦片任务，仍为当前图额外保活。其他场景持续加载可能延后实际释放和满额场景的换图。未挂载且被替换的候选无需等待清理缓存即可释放。业务方和 SDK 的额外强引用仍可能延长地图寿命。

## 插件与多场景管理

[场景管理器](SceneCore/SceneGraph/SceneGraphManager.cpp) 只登记初始化完成的场景。创建、查询、窗口操作和工具选择在所属线程执行。主窗口和子窗口均按实际归属查询，空值及未绑定对象返回空指针。场景只能删除自己的子窗口，失败时保留传入指针。每个场景通过 `QPointer` 弱关联一个 QML 条目，同一管理器下不能抢占其他场景的条目。传入空指针、重新绑定或销毁条目均会解除原关联。

[QtOsgItem](Inc/Qml/QtOsgItem.h) 创建的场景在条目存活期间保留。[QtOsgRenderer](SceneCore/Window/Qml/QtOsgRenderer.cpp) 释放时只注销自己的渲染登记，重建沿用原场景、业务节点和拾取 ID。条目销毁时先解除绑定，再由管理器在所属线程回收场景。显式删除场景会先使条目和渲染器的访问失效。若场景已转绑到其他存活条目，原条目销毁时保留该场景，由管理器负责回收。使用 `QtOsgItem` 的程序须随本次类布局变更重新编译。

[QtSceneGraph](SceneCore/SceneGraph/QtSceneGraph.cpp) 管理当前绑定和渲染器序号。条目仅在当前渲染器就绪后转发输入、启动唯一的刷新定时器，旧就绪通知和旧纹理不会交给后继渲染器。[QtRender](SceneCore/SceneGraph/QtRender.cpp) 在原上下文仍有效且属于同一共享组时复用它。跨组时先在渲染线程验证新上下文，再于帧间释放当前窗口的图形资源，更新 OSG 上下文 ID。有效 FBO 上准备失败时保留场景。每次绑定或重建最多自动重试 6 次，间隔从 25 毫秒倍增至 800 毫秒。一次只保留一个延迟请求，就绪、重建、解绑或销毁后旧请求失效。耗尽次数后停止自动重试，后续外部刷新或重建仍可恢复。

[插件加载入口](Inc/Inner/PluginLoader.h) 按 `GetExePath()` 定位主插件 `Plot` 和 `Tool`。主库或必需导出缺失时，场景创建返回空指针。每个场景的节点与工具工厂在首次登记时分别固定自己的绝对目录，不从 PATH 中借用同名插件。 检查文件是否存在时使用本次解析的绝对路径。在 Windows 下，多个场景通过不同硬链接名加载同一 DLL 时，`QLibrary::fileName()` 可能返回先前加载过的别名，不能用它反查当前清单的文件。

* `MapPlugin/Plot/NodeFactory.dll` 和 `MapPlugin/Tool/ToolFactory.dll` 是文本清单。每行写接口名和不带后缀的库名，以空白分隔，例如 `IPointPick Pick`。库名可含英文字母、数字、下划线和短横线。跳过空行、注释及格式错误的行，同一接口映射到不同库时拒绝该接口。成功读取清单后，修改映射需重建场景。
* [节点工厂](Plot/PlotManager/MapNodeFactory.cpp) 和 [工具选择器](Tool/ToolSelector/ToolSelector.cpp) 按需检查 `QueryInterface` 与对应的创建导出。查询返回 `true` 时须包含所请求的接口，返回 `false` 时兼容旧插件的单接口约定。缺少库时不会缓存失败结果，恢复文件后可在原场景重试。已成功加载的库随进程保留，关闭单个场景不会卸载其他场景或待处理回调仍在使用的代码。
* 节点插件应返回归当前场景所有的新实例。工厂检查场景、重复登记、OSG 接口是否属于同一完整对象，并在初始化后确认节点寿命、所属线程和实际根节点。登记成功后才能对外返回或按 ID 查找。本场景非法新实例走退役清理，其他场景和已登记对象仍归原持有者管理。
* [节点创建模板](Inc/Plot/NodeCreate.h) 对节点和组的实际接口做类型检查，创建失败返回空指针。地图点、线、多边形和三维多边形通过 [地图几何模板](Inc/Inner/ImplMapSceneGeometry.hpp) 在登记前检查同一场景的绘制依赖，初始化时直接绑定已检查的对象。缺少依赖时工厂不发布外层节点，调用方可在插件恢复后重新创建。已登记的内部节点由场景工厂管理，调用方无需释放。
* 三维地图需要有效的 `IEllipsoidSensor`。缺少它时，首次创建三维场景失败，切换中的场景则保留原图。卫星在登记前检查绘制、定位和组装结果，失败不保留新建的卫星图层。背景缺失时相机照常清除颜色和深度，单个行星缺少绘制依赖只跳过该行星。
* `ExternShape` 的圆、圆弧、矩形、扩展线、地标和示例标签缺少必需节点时，节点访问器返回空指针，设置操作可安全调用，编辑失败返回 `false`。地标图片可选，图片插件恢复后可在原地标上重试，位置和文字保持不变。两个示例只为可用的内容申请绘制图层，跳过不可用的独立图形。 [QML 示例](LoadQmlMap/PlotMap.cpp) 通过 `SDK_CONFIG *= OSG` 使用 `Path.pri` 的依赖路径。`ClearLayer()` 依据原地图、图层和节点身份，只移除本对象添加的内容，保留图层及其他对象的绘制。重复清空或同名图层替换均安全。
* `SelecteTool()` 在新工具初始化成功后才替换当前工具。缺少库、缺少导出、工厂返回空或初始化失败时，当前 ID 和事件处理器保持不变。替换、取消与关闭时先让旧拾取回调失效，再从视图解绑。取消前排队、取消后才送达的结果会被丢弃。
* 工具插件按 [IToolBase.h](Tool/IToolBase.h) 实现三参数 `CreateTool(ISceneGraph*, CToolSelector*, const std::string&)`，返回 `IToolBase*`。旧二参数插件须重新编译。Analysis、Measure 和独立工程 Sound 的工厂仍返回空指针，未启用新工具功能。

## Windows 定向验证

在已加载 MSVC x64 环境的 PowerShell 中，使用现有 qmake 构建目录和 jom。先增量构建本地 Debug 依赖，确认 `Lib` 下有本次的 `OsgExternd.dll`、`SceneCored.dll`、`Plotd.dll`、`Toold.dll` 和 `ExternShaped.dll`，`../Bin/Data` 下有配套的 `GLSL` 目录和 `fonts/courbi.ttf`。若 jom 不在 PATH 内，传入 `-Jom` 指定已有的可执行文件。

若编译中先出现 PDB 通信错误 `C1090`，随后出现 `D8027` 无法执行 `c2`，先检查现有 VS 是否正在维护。若同一安装目录下的 `VsDevCmd.bat` 或 `c2.dll` 暂时缺失，等工具恢复，再重新加载 x64 环境，核对 `VCToolsVersion`、编译器和链接器路径后增量编译受影响模块。保留原 Qt 构建目录及 `Path.pri`。

```powershell
pwsh -NoProfile -File tests/NodeFrame/run.ps1 -BuildRoot build/Desktop_Qt_6_11_1_MSVC2022_64bit-Debug -OpenGL
pwsh -NoProfile -File tests/NodeFrame/run.ps1 -BuildRoot build/Desktop_Qt_6_11_1_MSVC2022_64bit-Debug -Maps
pwsh -NoProfile -File tests/NodeFrame/run.ps1 -BuildRoot build/Desktop_Qt_6_11_1_MSVC2022_64bit-Debug -Quick
pwsh -NoProfile -File tests/NodeFrame/run.ps1 -BuildRoot build/Desktop_Qt_6_11_1_MSVC2022_64bit-Debug -Plugins
```

[测试工程](tests/NodeFrame/NodeFrame.pro) 通过 `SoftSDK.pri` 复用 [Path.pri](Path.pri) 的 `NEWGL3PATH`。启动脚本读取 qmake 输出的 SDK 路径，优先加载该目录下的 DLL。若程序在入口前报 `0xC0000139`，先核对实际加载的 DLL 和缺失的导出函数。本机系统目录的旧版 `zlib1.dll` 缺少配套 GDAL、libpng 所需的符号。

`-Plugins` 完整联测须同时通过 OpenGL、插件、地图检查，并在独立进程收到 `NodeFrame Quick: PASS`。

[节点回归](tests/NodeFrame/main.cpp) 在真实渲染队列处理颜色期间暂停回调，跨线程设置颜色、光照、裁剪和点选，检查当前帧的旧值及下一帧的新值。几何回归在转换回调内替换点集，验证两帧顶点、越界查询和跨节点隔离。图片、文字及附着标签分别检查调用时的请求值和帧后的 OSG 掩码。旧实现会漏掉下一帧颜色和混合变化，并在调用时直接改掩码。修复后本机 Debug 的 `-Plugins` 联测通过，包含 OpenGL、地图与插件回归，合计 0 失败。

[能力和传感器回归](tests/NodeFrame/main.cpp) 对照实际装到节点上的 `StateSet`、另一个实例和缓存原型。闪烁原型本身包含红色和 1 秒间隔，断言它们保持默认值。另检查组合创建与移除、手工状态保留、平整区域上限与索引复用、同帧重建、脉冲方向与零值、背面剔除和置顶查询的帧交接。

其余回归覆盖大气与深度状态、闪烁组、LOD 重试、图片隔离及延迟加载、文字点选，并通过生产队列、节点工厂和 Qt 场景验证并发投递、回调内重入和撤销、地址复用、重新挂载、双向解绑、跨线程回收、插件缺失后重试、启动前关闭、渲染回调内请求关闭及场景重建。 [闪烁像素回归](tests/NodeFrame/FlashPixels.hpp) 使用现有 GLSL 和离屏 FBO，在固定相位读取三块区域的像素，验证关停、重启、改色、改频、子节点能力及组间隔离。

[工厂回归](tests/NodeFrame/FactoryLifecycle.hpp) 覆盖附着通知中撤销与重订、宿主与标签两种回收顺序、外层地图节点回收后内部几何继续工作、转换器替换，以及 HUD 点击、双击和拖动中的退订与旧控件失效。[场景回归](tests/NodeFrame/SceneLifecycle.cpp) 在真实窗口事件中验证回调内退订和外部线程等待在途回调。[地图和工具回归](tests/NodeFrame/MapSwitch.cpp) 覆盖排队拾取时同址重订、回调中删除并重建图层、位置节点绑定与解绑、卫星原图层失效、跟踪目标替换与回收、跟踪视角帧交接、跨场景拒绝以及切图后取消跟踪。同一套工厂回归验证跨组循环拒绝、多父组、跨线程结构操作、光照与显隐回调重入。[工厂输入回归](tests/NodeFrame/FactoryValidation.hpp) 使用真实场景检查空指针、错误接口、无实际节点、跨场景借用、重复登记和关闭销毁。

[视域回归](tests/NodeFrame/FactoryLifecycle.hpp) 对比同状态位的两组节点、组外节点及缓存对象，检查组光照、同帧取消、重新挂接、归属切换和组销毁。[真实插件回归](tests/NodeFrame/MapSwitch.cpp) 将同一地图位置挂在视域相机和图层上，核对深度附件、投影参数与拾取 ID 的跨场景隔离，并确认解绑后图层和绘制对象保留。LOD 等待子节点时检查父组没有重复提交状态，挂接时检查两个新子节点各提交一次光照。新增回归在旧实现上复现了公共节点转换失败和视域状态污染，修复后 `-Plugins` 联测报告 0 失败。

[图片用例](tests/NodeFrame/MemoryImages.hpp) 覆盖复制与移动、长度校验、行序、外部缓冲失效、多来源切换、失败重试和实例样式隔离。[资源用例](tests/NodeFrame/ResourceCache.cpp) 验证四个加载线程与清理线程并发运行、多场景隔离、强引用保活、最后一个引用释放、字体复用和模型刷新。模型用例实际写入并读回本地 `.osgt`，通过代理的 `addChild()` 控制新旧回调顺序，包括加载器销毁后的回调。坏图和缺图用例会产生 `retry.png`、`retry.bmp` 的预期读取错误，并检查文件修复后能否重试成功。

`-OpenGL` 在两轮场景中各渲染四帧，首轮另做 11 帧双视口验证，检查视点、Home 返回、投影比例、背景、并发设置和截图启停。前两帧完成后才向观察者派发截图，检查像素副本独立。第三帧排队后退订并在同一地址重订，旧截图、眼点和视线消息必须丢弃，第四帧应正常交付。关闭后验证副本仍可读，并检查共享上下文与双缓冲纹理的释放和重建。普通 Qt 视口绑定非零 FBO，读写目标使用 `GL_COLOR_ATTACHMENT0`。若误用 `GL_BACK`，OSG 可能在 `RenderBin::draw` 后报告 `invalid operation`，即使进程退出码为零，脚本也会判定失败。若未指定任何测试开关，脚本只执行无需 OpenGL 的回归。

`-Maps` 包含 `-OpenGL`。先增量构建 Debug 版 Map、MapShape、SceneShape、SatelliteShow 和 SpaceBackGround 插件。脚本在构建目录的 `tests/NodeFrame/map-runtime` 下为本轮 DLL 和现有 `../Bin/MapPlugin/Plot/NodeFactory.dll` 建立同卷硬链接，用目录联接访问 `../Bin/Data`。数据目录需包含 `Earth/Projected.earth`、`Earth/Geocentric.earth`、`ProjData/proj.db` 和 `GdalData`。

`-Plugins` 包含 `-Maps`，成功后再单独执行 `-Quick`。插件回归另需 Debug 版 Pick、Analysis 和 Measure。脚本只在 `tests/NodeFrame/plugin-runtime` 中模拟缺库、错误导出、清单冲突和依赖恢复。保留先跑插件再跑地图的顺序，以覆盖 DLL 别名对后续场景的影响。回归检查工具切换失败、重复取消、拾取结果迟到、双场景主子窗口归属、QML 条目重绑与销毁，以及活动工具所在场景关闭后另一场景继续渲染。

独立的 `mapshape-only` 目录先提供 MapShape，再分步恢复绘制和图片插件。真实工厂、`ExternShape`、`CSimpleLabel` 和 `CPlotMap` 共同验证依赖缺失、无残留图层、同场景重试和跨场景隔离。Qt 6.11.1 和 MSVC x64 Debug 下，插件、地图和离屏 OpenGL 联测通过，NodeFrame 报告 0 失败。另行构建了 `LoadMap` 和 `LoadQmlMap`，上述离屏回归不覆盖两个示例的全部界面交互。

插件报 127 时先核对实际加载的绝对路径与导出，`SetDllDirectory` 会改变 DLL 搜索顺序。Windows 日志出现 `Pickd.so` 时，检查平台宏与头文件顺序。[ISceneCore.h](Inc/ISceneCore.h) 同时识别编译器的 `_WIN32`，使未先包含 Qt 头文件的模块也能选择正确的 DLL 后缀。

[地图回归](tests/NodeFrame/MapSwitch.cpp) 使用真实插件和离屏渲染，覆盖二三维往返、同帧取消、加载失败后原路径重试、同维换图、图层迁移与移除、跨场景拒绝、卫星和轨道显隐、场景重建及首次加载前创建图层。显隐用例核对同名业务层优先、单参数切换、明确设值、迁移和同名替换隔离。用真实 `oe.rex.createchild` 任务阻塞回收，验证两个场景各自能换出 4 张地图，满额后合并、失败保留与取消。满额期间另连续提交 10 个不同候选，在清理缓存前检查被替换实例已释放，并记录每次返回时仍存活的候选峰值。放行并清理闲置缓存后旧图弱引用失效。关闭用例在队列繁忙时要求 1.8 秒内返回，检查旧图仍存活，放行后无后续渲染帧也要释放。测试任务退出时，其他 SDK 工作可能仍在继续。先停帧并等待整个队列空闲，调用 `ClearNoUse()` 清理闲置缓存，再检查弱引用和恢复渲染后的生效地图。固定渲染若干帧无法证明回收已完成。

重挂用例对照常驻位置节点验证变换和地平线裁剪，检查重复添加、同帧撤销、多图层独立挂接、地形绑定及旧回调迟到通知。多视口用例检查主窗口、附加视口和等待上下文的子窗口，覆盖窗口删除重建、跟踪路径、自转期间换图、独立视点恢复和双场景隔离。[视点回归](tests/NodeFrame/MapSwitch.cpp) 在渲染线程向主视口和附加视口的实际操作器发送覆盖各自焦点的地形更新，分别在同维换图、退出自转和手动平移后核对回调返回时及后续帧的地理焦点与距离。

地图联测还检查首帧前图层显隐、覆盖网格及颜色重建、并发位置和地形更新、三维首次加载前的日期与大气显隐、夜间光照、主视口定位、鼠标事件顺序与换图隔离，以及示例清层时保留同层的其他内容。

调试地图回归时，先用 [run.ps1](tests/NodeFrame/run.ps1) 启动 `-Maps`，再附加到本次 `NodeFramed.exe` 子进程。直接用 CDB 启动可能优先加载共享 `Bin` 中的旧库或系统 `zlib1.dll`，导致入口点错误 `0xC0000139`。可用 `ModLoad` 核对核心库来自工程 `Lib`，`zlib1.dll` 来自 `Path.pri` 指定的 SDK。一次带临时诊断的中间版本曾发生访问冲突 `0xC0000005`，没有可用的崩溃堆栈。移除诊断并完成视点恢复修正后，附加 CDB 和普通运行均未复现，原因尚未确定。

[Qt Quick 回归](tests/NodeFrame/QuickLifecycle.cpp) 可用 `-Quick` 单独运行，复用地图插件准备步骤，在构建目录的 `tests/NodeFrame/quick-runtime` 内运行。先验证渲染器交叠、条目与渲染器两种销毁顺序、显式删除和转绑。准备失败用例用空尺寸触发实际失败，验证定时重试、次数上限、恢复出图和旧渲染器退出后迟到请求失效。随后用 `QQuickRenderControl` 检查同一上下文、同组和跨组重建后的实际像素、业务节点及拾取 ID，并验证另一场景持续出图。同一上下文直接让原窗口失效并重新初始化。Qt 6 的 `invalidate()` 可保留原图形设备，切换上下文时需保留同一条目、重建离屏窗口与渲染控制器，并在同步后断言 Qt Quick 实际采用了请求的上下文。

Windows 上，Qt Quick 出图须确保 Qt 与 OSG 使用同一份桌面 OpenGL 3.3 或更高版本的实现。Qt 自动选择 `opengl32sw.dll` 时，OSG 仍可能通过系统 `opengl32.dll` 取不到当前上下文，旧绘制路径曾出现访问冲突 `0xC0000005`。测试在绘制前输出两端的版本、厂商和渲染器。若实现不一致，图形回归返回失败。未就绪路径能跑完三帧只说明条目仍可安全释放。

当前桌面仅支持 GDI OpenGL 1.1 时，可在原命令后加 `-QtSoftwareRoot` 和一个与 Qt 安装在同一卷的可写临时目录。脚本从 qmake 所在目录选用 `opengl32sw.dll`，在独立目录中将它硬链接为 `opengl32.dll`，只复制本次生成的测试程序，结束后清理临时文件。Qt 自带的 Mesa 11.2.2 默认提供 OpenGL 3.0。软件测试先用 WGL 创建真实的 3.3 核心上下文完成 Qt 探测，再核对实际版本。驱动不支持时仍返回失败。

软件模式在启动时让 osgEarth 对同一个 WGL 核心上下文执行一次能力查询，随即恢复原窗口接口。若 osgEarth 另开默认窗口探测，可能按 GLSL 1.30 生成 `TMSImageLayer` 着色器，接口块编译失败后地形绘制曾触发访问冲突。验收时确认日志包含 `GLSL=330 core=1` 或等效的更高版本，Qt、OSG 与实际绘制上下文版本一致。

本机 Qt 6.11.1、MSVC 14.52 x64 Debug 和 Qt 自带 Mesa 11.2.2 OpenGL 3.3 核心模式下，`NodeFrame` 和完整 `-Plugins` 联测均报告 0 失败。完整联测中两轮生命周期共 8 帧，额外视口回归 11 帧。插件和地图回归均通过，连续切图时每次请求返回后仍存活的候选峰值为 1。独立进程通过 Qt Quick 归属、失败重试及上下文重建出图验证。上述出图结果只覆盖离屏软件渲染。

若换图后距离漂移，先对比 `handleTileUpdate()` 前后的焦点、距离和相机位置。旧实现中，地形瓦片加载后 SDK 沿视线重新求交，一次回调就使主视口距离从 150,000 米变为约 155,192 米，相机位置几乎不变。下一次换图会保存这个已经偏移的视点。只在换图当帧恢复一次视点无法覆盖后续到达的瓦片。

以上验证未覆盖远程地图服务、完整业务数据集、硬件 OpenGL、可见窗口交互、VR 和通用 OSG 后台分页器的实际调度。开启 `NEED_VR` 时，`ShowOnVR()` 和 `ShutDownVR()` 仍直接修改帧内读取的设备状态，后续需统一由渲染线程管理设备启停及释放。

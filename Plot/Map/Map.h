#ifndef CMAP_INCLUDE_HEADER_H
#define CMAP_INCLUDE_HEADER_H
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <thread>
#include <vector>
#include <osg/Depth>
#include <osgEarth/MapNode>
#include <osgEarth/VisibleLayer>
#include <osgEarth/Lighting>
#include <osgEarth/LogarithmicDepthBuffer>
#include <Plot/Map/IMap.h>
#include <Inner/Common/ImplSceneGroup.hpp>
#include <Inner/OsgExtern/IOsgMapSceneNode.h>
#include <Inner/ThreadSafety/ObserverList.h>
#include <SceneGraph/IWindow.h>
#include <osgEarth/AutoClipPlaneHandler>

class CSpaceEnv;
class ISceneGraph;
class CAtmosphere;

class CMapLayer;
typedef std::map<std::string,CMapLayer*> UserLayers;


class CMap:public ImplSceneGroup<IMap>,public IWindowMessageObserver,public IOsgMapStateProvider
{
    friend class CMapNodeChanged;
public:
    CONSTRUCTOR(CMap,ImplSceneGroup<IMap>)
    ~CMap();
    void PrepareForRemoval() override;

    /**
     * @brief 初始化地图
     * @param 地图路径
     */
    bool LoadUserMap(const std::string& sFileName,bool bRef,bool bRefresh) override;

    /**
     * @brief 设置地图类型
     * @param type
     */
    void SetType(MapType type)
    {
        std::lock_guard<std::mutex> lock(m_stateMutex);
        if(!m_initialized && std::this_thread::get_id() == m_ownerThread)
        {
            m_initialType = type;
        }
    }

    OsgMapState CurrentMapState() const override;

    /**
     * @brief 注册消息
     */
    void SubMessage(IMapMessageObserver* pMsgObr) override;

    /**
     * @brief 取消注册消息
     */
    void UnSubMessage(IMapMessageObserver* pMsgObr) override;

    /**
     * @brief 坐标转换
     * @param nX        屏幕坐标X
     * @param nY        屏幕坐标X
     * @param geoPos    地理坐标
     * @param TranType  转换类型 0表示从屏幕坐标转换成地理坐标，1表示由地理坐标转换成屏幕坐标
     * @return
     */
    bool ConvertCoord(int& fX, int& fY, ScenePos &geoPos, short TranType) override;

    /**
     * @brief 获取指定位置的高程
     */
    float GetHeight(float fLon, float fLat)override;

    /**
     * @brief 获取地图图层
     * @return
     */
    virtual MapLayers GetMapLayers() const override;

    /**
     * @brief addExternMapLayerLoadPath 动态添加删除地图图层
     */
    virtual void addExternMapLayerLoadPath(int, const std::string&) override;
    virtual void removeExternMapLayer(const std::string&) override;

    /**
     * @brief 切换地图图层的请求可见状态
     * @param
     */
    virtual void SetLayerVisible(const std::string& sLayerName) override;
    /// 请求指定可见状态，由统一帧入口生效。
    void SetLayerVisible(const std::string& sLayerName,bool visible) override;

    /**
     * @brief 创建图层
     * @return
     */
    IMapLayer* CreateLayer(const std::string&) override;
    virtual bool RemoveLayer(IMapLayer*&) override;
    virtual bool RemoveLayer(const std::string& sLayerName) override;
    /**
     * @brief 清空所有图层
     */
    void ClearLayers() override;

    /**
     * @brief 更改地图类型
     */
    virtual void ChangeMapType(MapType mapType) override;
    MapType GetMapType()const override{return CurrentMapState().type;}

    /**
     * @brief 获取地惯系节点
     * @return
     */
    virtual ISpaceEnv* GetSpaceEnv() override;

    /**
     * @brief 设置地球是否自转
     */
    void SetEarthSelfRotate(bool) override;

    /**
     * @brief 设置显示大气效果
     */
    void SetShowAtmosphere(bool)override;

    /**
     * @brief 设置黑夜的颜色
     */
    void SetNightColor(const SceneColor& rColor) override;

    /**
     * @brief时间更新
     */
    void DateChanged() override;

    /**
     * @brief 鼠标移动消息
     */
    void MouseMove(MouseButtonMask, int, int)override;
    /**
     * @brief 鼠标点击消息
     */
    void MouseDown(MouseButtonMask, int, int)override;

    /**
     * @brief 鼠标双击消息
     */
    virtual void MouseDblClick(MouseButtonMask, int, int) override;
    /**
     * 设置锁定视角
     */
    virtual void SetLockView(bool) override;

    /**
     * @brief 设置视角
     */
    virtual void SetViewPos(const ScenePos& ) override;

    double getSimulationTime() override;

    virtual double getEvelation(double,double)override;
protected:
    /**
     * @brief 初始化节点
     */
    void InitNode() override;

    // 由模板帧入口在属性锁内调用。
    void CaptureFrameProperties() override;

    /**
     * @brief 更新节点
     */
    void UpdateNodeFrame() override;

    /**
     * @brief 加载地图
     */
    bool LoadMap(MapType type,const std::string& path,bool refresh,bool initial=false);

    /**
     * @brief 初始化3D灯光
     */
    void Init3DLight(const OsgMapState& state);

    /**
     * @brief 从指定位置删除图层
     */
    bool RemoveLayer(UserLayers::iterator itor);

    enum class MouseInputType
    {
        Move,
        Down,
        DblClick
    };
    struct MouseInput
    {
        MouseInputType kind{MouseInputType::Move};
        MouseButtonMask button{UNKNOWN_BUTTON};
        int x{};
        int y{};
        osg::observer_ptr<osgEarth::MapNode> map;
        ObserverList<IMapMessageObserver>::Batch observers;
    };
    void RequestMouseInput(MouseInputType kind,MouseButtonMask button,int x,int y);
    void RequestLayerVisibility(const std::string& name,bool toggle,bool visible);
    void RetireMap(osgEarth::MapNode* node,osg::Node* root);

    void GetXYZ(double dLon,double dLat,double dHeight,double& x,double& y ,double&z  )override;
    void GetPOS(double x,double y,double z,double& dLon,double& dLat ,double&dHeight  )override;

    void getScreenXY(int& x,int& y) ;
protected:
    // 请求值由 m_stateMutex 保护；已生效模式只保存在 m_state。
    bool   m_requestedSelfRotate{false};
    bool   m_requestedLockView{false};
    // 以下属性请求由继承的 m_propertyMutex 保护。
    bool   m_bDateChanged{false};
    bool   m_bNightColorChanged{false};
    bool   m_bAtmosphereChanged{false};
    bool   m_hasAtmosphereRequest{false};
    bool   m_requestedShowAtmosphere{true};
    // 帧快照仅由渲染线程消费，二维期间保留未应用的三维属性标记。
    double m_frameMJD{};
    bool   m_frameDateChanged{false};
    bool   m_frameNightColorChanged{false};
    bool   m_frameAtmosphereChanged{false};
    bool   m_frameShowAtmosphere{true};
    SceneColor m_frameNightColor;
    bool   m_bInstelld{false};
    double m_dPreMJD{-1.};
    time_t m_tNow;

    SceneColor m_stNightColor = []()
    {
        SceneColor color;
        color.fR = color.fG = color.fB = 0.1f;
        return color;
    }();
    ObserverList<IMapMessageObserver> m_setObserver;
    // 内部地图根与 AddSceneNode 添加的业务子节点分开管理。
    osg::ref_ptr<osg::Group>   m_pMapRoot;
    osg::ref_ptr<osg::Group>   m_p3DRoot;
    osg::ref_ptr<osg::Group>   m_pNoTran2DMapNode;
    osg::ref_ptr<osg::MatrixTransform> m_pLeftTran;
    osg::ref_ptr<osg::MatrixTransform> m_pRightTran;
    osg::ref_ptr<osg::MatrixTransform> m_pRotateNode;

    // 配置、合法候选和已生效快照分别管理；快照只在帧入口切换。
    mutable std::mutex m_stateMutex;
    mutable std::recursive_mutex m_layerMutex;
    const std::thread::id m_ownerThread{std::this_thread::get_id()};
    MapType m_initialType{MAP_3D};
    OsgMapState m_state;
    OsgMapState m_candidate;
    // 资源根可能包裹 MapNode，活动图和候选必须持有原始根。
    osg::ref_ptr<osg::Node> m_stateRoot;
    osg::ref_ptr<osg::Node> m_candidateRoot;
    // 由 m_stateMutex 保护；帧入口摘批后在所有业务锁外拾取并通知。
    std::vector<MouseInput> m_pendingMouse;
    bool m_initialized{false};
    bool m_acceptRequests{true};
    bool m_hasCandidate{false};
    bool m_notifyCandidate{false};
    bool m_mapAttached{false};
    std::set<std::string> m_rejectedPaths;
    // 仅帧线程维护实际挂接关系，不再排队保存旧地图的图层操作。
    std::vector<osg::ref_ptr<osgEarth::Layer>> m_attachedLayers;
    // 模块统一保活；弱记录只统计本场景尚未摘取的不同退役实例。
    std::vector<std::weak_ptr<void>> m_retiredMaps;
    struct LayerVisibilityRequest
    {
        osg::observer_ptr<osgEarth::MapNode> map;
        osg::observer_ptr<osgEarth::VisibleLayer> layer;
        bool visible{true};
    };
    // 由 m_layerMutex 保护，绑定地图与图层实例，不按名称延迟查找。
    std::vector<LayerVisibilityRequest> m_pendingLayerVisibility;
    bool m_layersDirty{false}; // 由 m_layerMutex 保护，无地图时保留。
    osgEarth::LogarithmicDepthBuffer m_logDepthBuffer;

    osg::ref_ptr<osgEarth::LightGL3> m_pLight;
    osg::ref_ptr<osg::Uniform>       m_pLightPosUniform;
    osg::ref_ptr<osg::Depth>         m_pDepth;

    /// 主视口位置
    osg::observer_ptr<osgViewer::View>            m_pView;

    UserLayers   m_userLayers;
    CSpaceEnv   *m_pSpaceEnv{};/// 空间背景
    CAtmosphere *m_pAtmosphere{};///大气效果
    IWindow* m_pSubscribedWindow{};
};

#include <NoQt.h>
extern "C"
{
    Q_DECL_EXPORT ISceneNode* CreateNode(ISceneGraph*pSceneGraph,const std::string& sInterfaceName);
    Q_DECL_EXPORT bool QueryInterface(std::string& sInterfaceName);
}
#endif // CEARTH_H

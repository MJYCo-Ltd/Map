#ifndef QT_VIEWPORT_H
#define QT_VIEWPORT_H

#ifdef NEED_VR
#include <openvr/openvr.h>
#endif

#include <QObject>
#include <QByteArray>
#include <osgGA/TrackballManipulator>
#include <osgGA/NodeTrackerManipulator>
#include <osg/observer_ptr>
#include <cstddef>
#include <memory>
#include <mutex>

#include <SceneGraph/IViewPort.h>
#include <SceneGraph/ISceneGraph.h>
#include <Inner/IOsgViewPoint.h>
#include <Inner/ThreadSafety/ObserverList.h>

class IRender;
class IOsgSceneNode;
class QtViewPointUpdateCallback;
class CMyEarthManipulator;
class QtViewHud;
struct CaptureImageCallback;
struct OsgMapState;

class QtViewPort :public QObject,public IViewPort,public IOsgViewPoint
{
    Q_OBJECT
    friend struct CaptureImageCallback;
    friend class ViewPortEventCallback;
    friend class QtRender;
public:
    explicit QtViewPort(IRender* pRender, ISceneGraph* pSceneGraph);
    ~QtViewPort();

    /**
     * @brief 获取视口的屏显控制类
     * @return
     */
    IViewHud* GetHud() override;

    /**
     * @brief 地图类型切换
     * @param emType
     */
    void ViewPointTypeChanged(ViewPointType emType) override;

    /// 由渲染线程消费本场景当前已生效的地图快照。
    void SyncMapView(const OsgMapState& state);

    void SetTrackNode(ISceneNode* pNode) override;
    ISceneNode* GetTrackNode()const override;

    /**
     * @brief 设置视点位置
     */
    void SetViewPoint(const SceneViewPoint&rViewPoint,unsigned int unTimes) override;
    SceneViewPoint GetViewPoint() override;

	virtual void SetTrackViewPoint(const SceneViewPoint&) override;
    /**
     * @brief 获取osgView
     * @return
     */
    osgViewer::View* GetOsgView()override;

    /**
     * @brief 每一帧的回调
     */
    void FrameEvent();

    /**
     * @brief 回到Home视点
     */
    void HomeViewPoint()override;

    /**
     * @brief 订阅消息
     * @return
     */
    bool SubMessage(IViewPortMessageObserver*)override;

    /**
     * @brief 订阅消息
     * @return
     */
    bool UnSubMessage(IViewPortMessageObserver*)override;

    /**
     * @brief 做为OSG的接口
     * @return
     */
    IOsgViewPoint* AsOsgViewPoint()override{return(this);}

    /**
     * @brief 开始截图
     */
    void BeginCapture() override;

    /**
     * @brief 停止截图
     */
    void EndCapture() override;

    void BeginAvoidDrag() override;
    void EndAvoidDrag()override;

    /**
     * @brief 锁定视角
     */
    void SetLockView(bool)override;

#ifdef NEED_VR
    /**
     * @brief 将视口的内容显示到VR上
     * @return true 打开VR成功 false 表示打开VR失败
     * @attention 失败原因见Log/ 下的log
     */
    virtual bool ShowOnVR() override;

    /**
     * @brief 关闭VR
     * @return 如果没有打开VR或者关闭VR成功 返回 true
     */
    virtual bool ShutDownVR() override;
protected:
    std::string GetTrackedDeviceString(vr::TrackedDeviceIndex_t unDevice, vr::TrackedDeviceProperty prop, vr::TrackedPropertyError *peError = NULL );
#endif
protected Q_SLOTS:
    void EyePos(double dX,double dY, double dZ);
    void LookDir(double dX,double dY, double dZ);
public Q_SLOTS:
    void CaptureImage(int nWidht, int nHeight,int nSize,QByteArray info);
protected:
    using PositionMessage = void (IViewPortMessageObserver::*)(const ScenePos&);
    void QueuePosition(PositionMessage message,double dX,double dY,double dZ);
    static void DeliverPosition(
        const ObserverList<IViewPortMessageObserver>::Batch& observers,
        PositionMessage message,double dX,double dY,double dZ);

    void DeliverCaptureImage(int nWidht,int nHeight,int nSize,const QByteArray& info,
                            const ObserverList<IViewPortMessageObserver>::Batch& observers);

    /**
     * @brief 删除从相机
     */
    void RemoveSlave();

    /**
     * @brief 更新当前视点
     */
    bool UpdateViewPoint(CMyEarthManipulator* pEarthManipulator);
    bool UpdateViewPoint(CMyEarthManipulator* pEarthManipulator,SceneViewPoint& point);
    void UpdateViewPoint(osgGA::OrbitManipulator* pManipulator,SceneViewPoint& point);
    void ViewPointTypeChanged(ViewPointType emType,const OsgMapState& state);
    void ConsumeRequests();
    void ApplyManipulatorSettings();
    void UpdateProjection();
    void RestoreMapViewPoint();
protected:
    std::list<osg::ref_ptr<osg::Camera>>           m_listStereoCamera;
    ObserverList<IViewPortMessageObserver>         m_pAllOserver;
    osg::ref_ptr<osgViewer::View>                  m_pView;
    osg::ref_ptr<CaptureImageCallback>             m_pPostDrawBack;       /// 绘制完成的回调
    osg::ref_ptr<CMyEarthManipulator>              m_p2DEarthManipulator; ///二维地图操作器
    osg::ref_ptr<CMyEarthManipulator>              m_p3DEarthManipulator; ///三维地图操作器
    osg::ref_ptr<osgGA::TrackballManipulator>      m_pSelfManipulator;    /// 没有地图的操作器
    osg::ref_ptr<osgGA::NodeTrackerManipulator>    m_pTrackManipulator;   /// 跟踪操作器
    struct TrackTarget
    {
        ISceneNode* borrowed{};
        std::weak_ptr<void> lifetime;
        osg::observer_ptr<osg::Node> node;
    };
    struct ViewPortRequests
    {
        SceneViewPoint viewPoint;
        double times{};
        std::size_t viewPointRevision{};
        bool viewPointChanged{false};
        bool homeRequested{false};
        bool homeAfterViewPoint{false};
        bool avoidDrag{false};
        bool avoidDragChanged{false};
        bool lockView{false};
        bool lockViewChanged{false};
        bool captureRequested{false};
        bool captureChanged{false};
        SceneViewPoint trackViewPoint;
        bool trackViewPointChanged{false};
    };
    /// 以下请求、发布值和目标登记由 m_trackMutex 保护。
    ViewPortRequests                               m_requests;
    SceneViewPoint                                 m_stPublishedViewPoint;
    std::size_t                                    m_publishedViewPointRevision{};
    TrackTarget                                    m_trackTarget;
    std::size_t                                    m_trackRevision{};
    /// 以下快照及操作器状态仅由渲染线程访问。
    TrackTarget                                    m_frameTrackTarget;
    std::size_t                                    m_frameTrackRevision{};
    std::size_t                                    m_frameViewPointRevision{};
    std::size_t                                    m_appliedViewPointRevision{};
    std::size_t                                    m_appliedTrackRevision{};
    std::weak_ptr<void>                             m_appliedTrackLifetime;
    bool                                           m_bTrackViewPointPending{false};
    bool                                           m_bTrackPathRefresh{false}; /// 仅由渲染线程刷新
    osg::observer_ptr<osg::Node>                   m_pManipulatorMapNode; /// 仅记录绑定身份，不保存地图状态
    ViewPointType                                  m_emType{View_Osg};
    ViewPointType                                  m_emPreType{View_Osg};
    double                                         m_dTimes{0.};
    bool           m_bViewPointChanged{false};
    bool           m_bViewPointRequestExplicit{false};
    bool           m_bInFrame{false};
    bool           m_bHomeRequested{false};
    bool           m_bHomeAfterViewPoint{false};
    bool           m_bAvoidDrag{false};
    bool           m_bAvoidDragChanged{false};
    bool           m_bLockView{false};
    bool           m_bLockViewChanged{false};
    bool           m_bCaptureRequested{false};
    bool           m_bCaptureChanged{false};
    StereoType     m_emStereo{ANAGLYPHIC};
    bool           m_bOpenStereo{false};
    bool           m_bStereoChanged{false};
    bool           m_bHomePointChanged{false};
    bool           m_bHomePointExplicit{false};
    bool           m_bUpdateProject{false};
    bool           m_bUpdateViewPort{false};
    bool           m_bBackColor{false};
    ProjectType    m_emProjectType{Perspective};
    SceneViewPoint m_stHomePoint;
    CameraViewPort m_stViewPort;
    SceneColor     m_stBackColor;
    double         m_dProjectionWidth{};
    double         m_dProjectionHeight{};
    double         m_dStereoWidth{};
    double         m_dStereoHeight{};
    SceneViewPoint m_stViewPoint;
    SceneViewPoint m_savedMapViewPoint; /// 自转期间保留的地理视点，不持有地图资源
    bool           m_bSavedMapViewPoint{false};
	SceneViewPoint m_stTrackViewPoint;									///跟踪视角
    QtViewHud*     m_pHud{};                                         /// 屏显根节点
    ISceneGraph*   m_pSceneGraph{};                                  /// 设置场景
    IRender*       m_pRender{};
#ifdef NEED_VR
    vr::IVRSystem *m_pHMD{};
    bool           m_bVRStatusChanged{false};
    bool           m_bOpenVR{false};
    unsigned int   m_nVrWidth{};
    unsigned int   m_nVrHeight{};
    std::list<osg::ref_ptr<osg::Camera>>           m_listVRCamera;    /// vr眼镜对应的相机
#endif
};

#endif // QT_VIEWPORT_H

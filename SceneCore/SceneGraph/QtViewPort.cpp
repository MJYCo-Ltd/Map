#include <osg/Stencil>
#include <osg/PolygonStipple>
#include <osgEarth/GeoData>
#include <osgEarth/CullingUtils>
#include <osgViewer/ViewerEventHandlers>
#include <algorithm>
#include <limits>
#include <QThread>
#include <SceneGraph/ISceneNode.h>

#include <Inner/IRender.h>
#include <Inner/IOsgSceneNode.h>
#include <Inner/OsgExtern/IOsgMapSceneNode.h>

#include "MyEarthManipulator.h"
#include "QtViewPort.h"
#include "QtViewHud.h"
#include "QtRender.h"
#include "DealViewPortChange.h"
#include "ViewPortEventCallback.h"

#ifdef NEED_VR
#include "VrCallBack.h"
#endif

namespace
{
/// 普通视角与 Home 保持相同的应用顺序，坐标和角度转换使用双精度。
void ApplyOrbitViewPoint(osgGA::OrbitManipulator* manipulator,const SceneViewPoint& point)
{
    manipulator->setDistance(point.fDistance);
    manipulator->setCenter(osg::Vec3d(point.stPos.dX,point.stPos.dY,point.stPos.dZ));
    manipulator->setHeading(osg::DegreesToRadians(static_cast<double>(point.fAzimuth)));
    manipulator->setElevation(osg::DegreesToRadians(static_cast<double>(point.fElev)));
}
}

/// 截屏
struct CaptureImageCallback:public osg::Camera::DrawCallback
{
    CaptureImageCallback(QtViewPort* pViewPort):m_pViewPort(pViewPort)
    {
        m_pImage = new osg::Image;
    }

    /// 重写父类方法
    virtual void operator () (osg::RenderInfo& renderInfo) const
    {
        auto view=renderInfo.getView();
        if(!view || !view->getFrameStamp() || !renderInfo.getState())
        {
            return;
        }
        const double dNowTime=view->getFrameStamp()->getReferenceTime();

        /// 由于每一帧截屏非必须，保证视频流畅即可
        /// 故此处截屏帧率为24帧即可
        if(!m_bHasCapture || dNowTime < m_dLastTime || dNowTime - m_dLastTime >= 0.04)
        {
            osg::GraphicsContext* gc = renderInfo.getState()->getGraphicsContext();
            if(!gc || !gc->getTraits())
            {
                return;
            }
            int width =gc->getTraits()->width, height=gc->getTraits()->height;
            const int maxDimension=(std::numeric_limits<unsigned short>::max)();
            if(width <= 0 || height <= 0 || width > maxDimension || height > maxDimension)
            {
                return;
            }
            const size_t size=static_cast<size_t>(width)*static_cast<size_t>(height)*4;
            if(size > static_cast<size_t>((std::numeric_limits<int>::max)()))
            {
                return;
            }

            ///读取像素信息抓图
            m_pImage->readPixels(0 , 0 , width , height , GL_RGBA , GL_UNSIGNED_BYTE);
            if(!m_pImage->data() || m_pImage->getTotalSizeInBytes() != size)
            {
                return;
            }
            const int dataSize=static_cast<int>(size);
            // 投递前真实复制，后续 readPixels 不会覆盖已排队的截图。
            const QByteArray bytes(reinterpret_cast<const char*>(m_pImage->data()),dataSize);

            /// 发送消息
            const auto observers = m_pViewPort->m_pAllOserver.Snapshot();
            QtViewPort* viewport = m_pViewPort;
            QMetaObject::invokeMethod(viewport,
                [viewport,observers,width,height,dataSize,bytes]()
                {
                    viewport->DeliverCaptureImage(width,height,dataSize,bytes,observers);
                },Qt::QueuedConnection);
            m_dLastTime=dNowTime;
            m_bHasCapture=true;
        }
    }
private:
    mutable double m_dLastTime{};
    mutable bool m_bHasCapture{false};
    osg::ref_ptr<osg::Image> m_pImage;
    QtViewPort* m_pViewPort;
};

/// 视点
QtViewPort::QtViewPort(IRender *pRender,ISceneGraph *pSceneGraph):
    m_pSceneGraph(pSceneGraph),
    m_pRender(pRender)
{
    m_pView = new osgViewer::View;
    // 随当前相机的 cull traversal 提供真实视口，不能缓存在共享线状态上。
    m_pView->getCamera()->addCullCallback(new osgEarth::Util::InstallCameraUniform);

    // 请求初值与相机实际清屏色一致，避免首次显式设置被错误去重。
    const auto& clearColor=m_pView->getCamera()->getClearColor();
    m_requestedProperties.backColor=SceneColor(clearColor.r(),clearColor.g(),
                                               clearColor.b(),clearColor.a());

    m_pView->getDatabasePager()->setUnrefImageDataAfterApplyPolicy( true, false);
    m_pView->getCamera()->setViewport(0,0,C_WINDOW_WIDTH,C_WINDOW_HEIGHT);

    m_pView->getCamera()->setDrawBuffer(GL_BACK);
    m_pView->getCamera()->setReadBuffer(GL_BACK);
    if(Ortho == m_emProjectType)
    {
        m_pView->getCamera()->setProjectionMatrixAsOrtho2D(0,C_WINDOW_WIDTH,0,C_WINDOW_HEIGHT);
    }
    else
    {
        m_pView->getCamera()->setProjectionMatrixAsPerspective(45,1.0,0.01,100.);
    }

    m_pView->addEventHandler(new osgViewer::StatsHandler);
    m_pView->addEventHandler(new ViewPortEventCallback(this));

    m_pSelfManipulator = new osgGA::TrackballManipulator;
    m_pView->setCameraManipulator(m_pSelfManipulator);

    /// 默认的
    m_stHomePoint.fAzimuth = 0.f;
    m_stHomePoint.fElev = 90.f;
    m_stHomePoint.fDistance = 12000e3;
    m_stHomePoint.stPos.dX = 118.8f;
    m_stHomePoint.stPos.dY = 32.1f;
    m_requestedProperties.homePoint=m_stHomePoint;
    UpdateViewPoint(m_pSelfManipulator.get(),m_stViewPoint);
    m_stPublishedViewPoint=m_stViewPoint;
}

/// 析构函数
QtViewPort::~QtViewPort()
{
    // 调用方已停帧；等待消息回调时不持有业务锁。
    m_pAllOserver.Close();
    /// 调用方已移除视口并等待绘制线程，回调不再持有视口裸指针。
    static_cast<QtRender*>(m_pRender)->Execute([this]()
    {
        if(m_pPostDrawBack)
        {
            m_pView->getCamera()->removePostDrawCallback(m_pPostDrawBack.get());
            m_pPostDrawBack = nullptr;
        }
    });
    m_pView->getEventHandlers().clear();
    if(m_pHud)
    {
        QtViewHud* hud = m_pHud;
        ISceneGraph* scene = m_pSceneGraph;
        /// 先禁止新调用，保活到当前帧结束，再解除 root 中的业务指针。
        hud->Retire();
        static_cast<QtRender*>(m_pRender)->Execute([hud, scene]()
        {
            hud->Retire();
            if(scene->GetRoot())
            {
                scene->GetRoot()->RemoveSceneNode(hud);
            }
            hud->PrepareForRemoval();
        });
        delete hud;
        m_pHud = nullptr;
    }
    {
        std::lock_guard<std::mutex> lock(m_trackMutex);
        m_trackTarget=TrackTarget{};
    }
    m_appliedTrackLifetime.reset();
    if(m_pTrackManipulator.valid())
    {
        m_pTrackManipulator->setTrackNodePath(osg::NodePath{});
        m_pTrackManipulator->setNode(nullptr);
    }
    m_pView->setCameraManipulator(nullptr,false);
    m_pTrackManipulator=nullptr;
    m_pView->setSceneData(nullptr);
}

void QtViewPort::SetTrackNode(ISceneNode* pNode)
{
    // 场景节点的归属检查和接口借用只允许在所属线程进行。
    if(QThread::currentThread() != thread())
    {
        return;
    }

    TrackTarget target;
    if(pNode != nullptr)
    {
        if(pNode->GetBoundSceneGraph() != m_pSceneGraph)
        {
            return;
        }
        auto osgNode=pNode->AsOsgSceneNode();
        if(osgNode == nullptr)
        {
            return;
        }
        target.lifetime=osgNode->GetLifetime();
        target.node=osgNode->GetRealNode();
        if(target.lifetime.expired() || !target.node.valid())
        {
            return;
        }
        target.borrowed=pNode;
    }

    std::lock_guard<std::mutex> lock(m_trackMutex);
    const bool sameLifetime=
            !m_trackTarget.lifetime.owner_before(target.lifetime) &&
            !target.lifetime.owner_before(m_trackTarget.lifetime);
    if(m_trackTarget.borrowed == target.borrowed && sameLifetime &&
       m_trackTarget.node.get() == target.node.get())
    {
        return;
    }
    m_trackTarget=target;
    ++m_trackRevision;
}

ISceneNode* QtViewPort::GetTrackNode()const
{
    TrackTarget target;
    {
        std::lock_guard<std::mutex> lock(m_trackMutex);
        target=m_trackTarget;
    }
    // 返回值仍是短借用；不通过业务指针查询跨帧状态。
    return !target.lifetime.expired() && target.node.valid() ?
                target.borrowed : nullptr;
}

/// 地图类型切换
void QtViewPort::ViewPointTypeChanged(ViewPointType emType)
{
    if(!m_bInFrame)
    {
        ConsumeRequests();
    }
    ViewPointTypeChanged(emType,ReadMapState(m_pSceneGraph->GetMap()));
}

void QtViewPort::SyncMapView(const OsgMapState& state)
{
    if(!m_bInFrame)
    {
        ConsumeRequests();
    }
    /// 普通查看模式统一由当前地图快照决定。
    ViewPointTypeChanged(View_Osg,state);
}

void QtViewPort::ViewPointTypeChanged(ViewPointType emType,const OsgMapState& state)
{
    if(emType == View_Osg || emType == View_2DMap || emType == View_3DMap)
    {
        emType=!state.node.valid() ? View_Osg :
                    (!state.Is3D() ? View_2DMap :
                     (state.selfRotate ? View_Osg : View_3DMap));
    }

    if(m_bLockView != state.lockView)
    {
        m_bLockView=state.lockView;
        m_bLockViewChanged=true;
        std::lock_guard<std::mutex> lock(m_trackMutex);
        if(!m_requests.lockViewChanged)
        {
            m_requests.lockView=state.lockView;
        }
    }
    ApplyManipulatorSettings();

    const bool tracking=m_emType == View_Node && m_pTrackManipulator.valid() &&
                        (emType == View_Osg ||
                         emType == View_2DMap || emType == View_3DMap);
    const auto currentType=tracking ? m_emPreType : m_emType;
    const bool mapChanged=m_pManipulatorMapNode.get() != state.node.get();
    const auto projectType=emType == View_2DMap ? Ortho : Perspective;
    if(m_emProjectType != projectType || emType != currentType || mapChanged)
    {
        m_emProjectType=projectType;
        m_bUpdateProject=true;
        std::lock_guard<std::mutex> lock(m_trackMutex);
        // 同步切图发布默认投影，帧中后来提交的显式请求留到下一帧。
        if(!m_requestedProperties.projectChanged)
        {
            m_requestedProperties.projectType=projectType;
        }
    }
    if(!state.node.valid())
    {
        m_bSavedMapViewPoint=false;
    }
    if(emType == currentType && !mapChanged)
    {
        UpdateProjection();
        return;
    }

    const bool mapView=emType == View_2DMap || emType == View_3DMap;
    CMyEarthManipulator* previous=nullptr;
    if(currentType == View_2DMap)
    {
        previous=m_p2DEarthManipulator.get();
    }
    else if(currentType == View_3DMap)
    {
        previous=m_p3DEarthManipulator.get();
    }

    if(emType == View_Osg &&
       (currentType == View_2DMap || currentType == View_3DMap))
    {
        /// 进入三维自转时独立保存地理视点，后续换图只保留数值。
        if(state.node.valid() && !m_bSavedMapViewPoint)
        {
            if(m_bViewPointChanged)
            {
                m_savedMapViewPoint=m_stViewPoint;
                m_bSavedMapViewPoint=true;
            }
            else
            {
                m_bSavedMapViewPoint=UpdateViewPoint(previous,m_savedMapViewPoint);
            }
        }
        /// 地理请求已转存为待恢复视点，不能交给 Trackball 或跟踪器。
        m_bViewPointChanged=false;
        m_bViewPointRequestExplicit=false;
        if(!m_bSavedMapViewPoint)
        {
            m_appliedViewPointRevision=m_frameViewPointRevision;
        }
    }

    if(mapChanged)
    {
        /// 普通地图换图保留有效视点，显式待设置的视点优先。
        if(mapView && !m_bViewPointChanged)
        {
            m_bViewPointChanged=UpdateViewPoint(previous);
        }

        /// 两个维度的操作器都失效，禁止再次使用旧地图的范围和地形参数。
        if(m_p2DEarthManipulator.valid())
        {
            m_p2DEarthManipulator->setNode(nullptr);
        }
        if(m_p3DEarthManipulator.valid())
        {
            m_p3DEarthManipulator->setNode(nullptr);
        }
        m_p2DEarthManipulator=nullptr;
        m_p3DEarthManipulator=nullptr;
        m_pManipulatorMapNode=state.node.get();
    }

    /// 跟踪期间更新退出跟踪后使用的模式，不中断当前跟踪。
    if(tracking)
    {
        m_emPreType=emType;
        m_bTrackPathRefresh=true;
    }
    else
    {
        m_emType=emType;
    }
    if(mapView)
    {
        auto& manipulator=emType == View_2DMap ?
                    m_p2DEarthManipulator : m_p3DEarthManipulator;
        const bool restoreMapViewPoint=m_bSavedMapViewPoint;
        const bool created=!manipulator.valid();
        if(created)
        {
            manipulator=new CMyEarthManipulator(
                        emType == View_2DMap ? MAP_2D : MAP_3D);
            manipulator->setNode(state.node.get());
            manipulator->AvoidDrag(m_bAvoidDrag);
            manipulator->SetLockView(m_bLockView);
            manipulator->InitHomePoint(m_stHomePoint);
        }
        if(!tracking)
        {
            m_pView->setCameraManipulator(manipulator.get(),false);
            /// View 安装操作器时可能传入场景根节点，明确绑定本次已发布地图。
            manipulator->setNode(state.node.get());
            if(created && !m_bViewPointChanged && !restoreMapViewPoint)
            {
                m_pView->getCameraManipulator()->home(0.0);
            }
        }
    }
    else if(emType == View_Osg && !tracking)
    {
        m_pView->setCameraManipulator(m_pSelfManipulator.get(),false);
    }
    /// 等待 FBO 的视口也立即更新投影，不执行包含 GL 操作的帧回调。
    UpdateProjection();
}

/// 获取屏显节点
IViewHud *QtViewPort::GetHud()
{
    if(nullptr == m_pHud)
    {
        m_pHud = new QtViewHud(m_pView,m_pSceneGraph);
        m_pHud->Init();
        m_pSceneGraph->GetRoot()->AddSceneNode(m_pHud);
    }
    return(m_pHud);
}

/// 设置视点
void QtViewPort::SetViewPoint(const SceneViewPoint & rViewPoint, unsigned int unTimes)
{
    std::lock_guard<std::mutex> lock(m_trackMutex);
    m_requests.viewPoint=rViewPoint;
    m_requests.times=unTimes;
    ++m_requests.viewPointRevision;
    m_requests.viewPointChanged=true;
    m_requests.homeAfterViewPoint=false;
}

/// 获取视点位置
SceneViewPoint QtViewPort::GetViewPoint()
{
    std::lock_guard<std::mutex> lock(m_trackMutex);
    // 已取入帧但尚未应用的请求仍然可读，业务线程不查询操作器。
    return m_requests.viewPointRevision != m_publishedViewPointRevision ?
                m_requests.viewPoint : m_stPublishedViewPoint;
}

void QtViewPort::SetTrackViewPoint(const SceneViewPoint& rViewPoint)
{
    std::lock_guard<std::mutex> lock(m_trackMutex);
    m_requests.trackViewPoint=rViewPoint;
    m_requests.trackViewPointChanged=true;
}

/// 获取视图类
osgViewer::View *QtViewPort::GetOsgView()
{
    return(m_pView.get());
}

void QtViewPort::ConsumeRequests()
{
    std::lock_guard<std::mutex> lock(m_trackMutex);
    auto& properties=m_requestedProperties;
    if(properties.stereoChanged)
    {
        m_emStereo=properties.stereo;
        m_bOpenStereo=properties.openStereo;
        m_bStereoChanged=true;
        properties.stereoChanged=false;
    }
    if(properties.homePointChanged)
    {
        m_stHomePoint=properties.homePoint;
        m_bHomePointExplicit=properties.homePointExplicit;
        m_bHomePointChanged=true;
        properties.homePointChanged=false;
    }
    if(properties.viewPortChanged)
    {
        m_stViewPort=properties.viewPort;
        m_bUpdateViewPort=true;
        m_bUpdateProject=true;
        properties.viewPortChanged=false;
    }
    if(properties.projectChanged)
    {
        m_emProjectType=properties.projectType;
        m_bUpdateProject=true;
        properties.projectChanged=false;
    }
    if(properties.backColorChanged)
    {
        m_stBackColor=properties.backColor;
        m_bBackColor=true;
        properties.backColorChanged=false;
    }
    if(m_requests.viewPointChanged || m_requests.homeRequested)
    {
        // 仅记录本次视角请求的先后关系，不受其他属性快照影响。
        m_bHomeAfterViewPoint=m_requests.homeAfterViewPoint;
    }
    if(m_requests.viewPointChanged)
    {
        m_stViewPoint=m_requests.viewPoint;
        m_dTimes=m_requests.times;
        m_frameViewPointRevision=m_requests.viewPointRevision;
        m_bViewPointChanged=true;
        m_bViewPointRequestExplicit=true;
        m_requests.viewPointChanged=false;
    }
    if(m_requests.homeRequested)
    {
        m_bHomeRequested=true;
        m_requests.homeRequested=false;
    }
    if(m_requests.avoidDragChanged)
    {
        m_bAvoidDrag=m_requests.avoidDrag;
        m_bAvoidDragChanged=true;
        m_requests.avoidDragChanged=false;
    }
    if(m_requests.lockViewChanged)
    {
        m_bLockView=m_requests.lockView;
        m_bLockViewChanged=true;
        m_requests.lockViewChanged=false;
    }
    if(m_requests.captureChanged)
    {
        m_bCaptureRequested=m_requests.captureRequested;
        m_bCaptureChanged=true;
        m_requests.captureChanged=false;
    }
    if(m_requests.trackViewPointChanged)
    {
        m_stTrackViewPoint=m_requests.trackViewPoint;
        m_bTrackViewPointPending=true;
        m_requests.trackViewPointChanged=false;
    }
    m_frameTrackTarget=m_trackTarget;
    m_frameTrackRevision=m_trackRevision;
}

void QtViewPort::ApplyManipulatorSettings()
{
    if(m_bAvoidDragChanged)
    {
        if(m_p2DEarthManipulator.valid())
        {
            m_p2DEarthManipulator->AvoidDrag(m_bAvoidDrag);
        }
        if(m_p3DEarthManipulator.valid())
        {
            m_p3DEarthManipulator->AvoidDrag(m_bAvoidDrag);
        }
        m_bAvoidDragChanged=false;
    }
    if(m_bLockViewChanged)
    {
        if(m_p2DEarthManipulator.valid())
        {
            m_p2DEarthManipulator->SetLockView(m_bLockView);
        }
        if(m_p3DEarthManipulator.valid())
        {
            m_p3DEarthManipulator->SetLockView(m_bLockView);
        }
        m_bLockViewChanged=false;
    }
}

/// 每一帧都会调用一次
void QtViewPort::FrameEvent()
{
    ConsumeRequests();
    m_bInFrame=true;
    const auto mapType=m_emType == View_Node ? m_emPreType : m_emType;
    if((mapType == View_2DMap || mapType == View_3DMap) &&
       (m_bViewPointRequestExplicit || m_bHomeRequested))
    {
        m_bSavedMapViewPoint=false;
    }

    ApplyManipulatorSettings();

    if(m_bUpdateViewPort)
    {
        m_pView->getCamera()->setViewport(m_stViewPort.nX,m_stViewPort.nY,
                                         m_stViewPort.nWidth,m_stViewPort.nHeight);
        m_bUpdateViewPort=false;
        m_bUpdateProject=true;
    }
    auto viewport=m_pView->getCamera()->getViewport();
    if(m_bOpenStereo && viewport &&
       (viewport->width() != m_dStereoWidth ||
        viewport->height() != m_dStereoHeight))
    {
        m_bStereoChanged=true;
    }

    if(m_bCaptureChanged)
    {
        // 启停只按本次快照的最后意图执行，回调始终由渲染线程维护。
        if(m_bCaptureRequested && !m_pPostDrawBack.valid())
        {
            m_pPostDrawBack=new CaptureImageCallback(this);
            m_pView->getCamera()->addPostDrawCallback(m_pPostDrawBack.get());
        }
        else if(!m_bCaptureRequested && m_pPostDrawBack.valid())
        {
            m_pView->getCamera()->removePostDrawCallback(m_pPostDrawBack.get());
            m_pPostDrawBack=nullptr;
        }
        m_bCaptureChanged=false;
    }

    if(m_bStereoChanged)
    {
        RemoveSlave();

        osg::DisplaySettings* ds= m_pView->getDisplaySettings();
        if(nullptr == ds)
        {
            ds =new osg::DisplaySettings(*osg::DisplaySettings::instance());
            m_pView->setDisplaySettings(ds);
        }

        ds->setStereo(false);
        if(m_bOpenStereo)
        {
            ds->setStereo(true);
            ds->setStereoMode(osg::DisplaySettings::StereoMode(m_emStereo));

            int nWidth(C_WINDOW_WIDTH),nHeight(C_WINDOW_HEIGHT);
            auto pViewport = m_pView->getCamera()->getViewport();
            if(pViewport)
            {
                nWidth=pViewport->width();
                nHeight=pViewport->height();
            }

            auto gc = m_pView->getCamera()->getGraphicsContext();
            switch(m_emStereo)
            {
            case QUAD_BUFFER:
            {
                osg::ref_ptr<osg::Camera> left_camera = m_pView->assignStereoCamera(ds, gc,0, 0, nWidth, nHeight, GL_BACK_LEFT, -1.0);
                left_camera->setClearMask(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
                left_camera->setRenderOrder(osg::Camera::NESTED_RENDER, 0);

                m_listStereoCamera.push_back(left_camera);
                osg::ref_ptr<osg::Camera> right_camera = m_pView->assignStereoCamera(ds, gc,0, 0, nWidth, nHeight,GL_BACK_RIGHT, 1.0);
                right_camera->setClearMask(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
                right_camera->setRenderOrder(osg::Camera::NESTED_RENDER, 1);
                m_listStereoCamera.push_back(right_camera);
                break;
            }
            case ANAGLYPHIC:
            {
                osg::ref_ptr<osg::Camera> left_camera = m_pView->assignStereoCamera(ds, gc,0, 0,nWidth, nHeight, GL_BACK, -1.0);
                left_camera->setClearMask(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
                left_camera->getOrCreateStateSet()->setAttribute(new osg::ColorMask(true, false, false, true));
                left_camera->setRenderOrder(osg::Camera::NESTED_RENDER, 0);

                m_listStereoCamera.push_back(left_camera);

                // right Camera right buffer
                osg::ref_ptr<osg::Camera> right_camera = m_pView->assignStereoCamera(ds, gc, 0, 0,nWidth, nHeight, GL_BACK, 1.0);
                right_camera->setClearMask(GL_DEPTH_BUFFER_BIT);
                right_camera->getOrCreateStateSet()->setAttribute(new osg::ColorMask(false, true, true, true));
                right_camera->setRenderOrder(osg::Camera::NESTED_RENDER, 1);
                m_listStereoCamera.push_back(right_camera);
                break;
            }
            case HORIZONTAL_SPLIT:
            {
                bool left_eye_left_viewport = ds->getSplitStereoHorizontalEyeMapping()==osg::DisplaySettings::LEFT_EYE_LEFT_VIEWPORT;
                int left_start = left_eye_left_viewport ? 0 : nWidth/2;
                int right_start = left_eye_left_viewport ? nWidth/2 : 0;

                m_listStereoCamera.push_back(m_pView->assignStereoCamera(ds,gc,left_start,0,nWidth/2,nHeight,GL_BACK,-1.0));
                m_listStereoCamera.push_back(m_pView->assignStereoCamera(ds,gc,right_start,0,nWidth/2,nHeight,GL_BACK,1.0));
                break;
            }
            case VERTICAL_SPLIT:
            {
                bool left_eye_bottom_viewport = ds->getSplitStereoVerticalEyeMapping()==osg::DisplaySettings::LEFT_EYE_BOTTOM_VIEWPORT;
                int left_start = left_eye_bottom_viewport ? 0 : nHeight/2;
                int right_start = left_eye_bottom_viewport ? nHeight/2 : 0;

                m_listStereoCamera.push_back(m_pView->assignStereoCamera(ds,gc,0,left_start,nWidth,nHeight/2,GL_BACK,-1.0));
                m_listStereoCamera.push_back(m_pView->assignStereoCamera(ds,gc,0,right_start,nWidth,nHeight/2,GL_BACK,1.0));
                break;
            }
            }
            m_dStereoWidth=nWidth;
            m_dStereoHeight=nHeight;
            m_pView->getCamera()->setGraphicsContext(0);
        }
        m_bStereoChanged=false;
    }
#ifdef NEED_VR

    if(m_bVRStatusChanged)
    {
        if(m_bOpenVR)
        {
            osg::DisplaySettings::instance()->setDisplayType(osg::DisplaySettings::HEAD_MOUNTED_DISPLAY);
            osg::DisplaySettings::instance()->setScreenDistance(1.5f);
            auto gc = m_pView->getCamera()->getGraphicsContext();

            /// 左眼看到的
            {
                osg::ref_ptr<osg::Texture2D> left_texture = new osg::Texture2D;

                left_texture->setTextureSize(m_nVrWidth, m_nVrHeight);
                left_texture->setInternalFormat(GL_RGBA);
                left_texture->setFilter(osg::Texture::MIN_FILTER,osg::Texture::LINEAR);
                left_texture->setFilter(osg::Texture::MAG_FILTER,osg::Texture::LINEAR);
                left_texture->setWrap(osg::Texture::WRAP_S,osg::Texture::CLAMP_TO_EDGE);
                left_texture->setWrap(osg::Texture::WRAP_T,osg::Texture::CLAMP_TO_EDGE);
                osg::ref_ptr<osg::Camera> left_camera = m_pView->assignRenderToTextureCamera(gc,m_nVrWidth, m_nVrHeight,left_texture);
                left_camera->setRenderOrder(osg::Camera::NESTED_RENDER, 0);
                left_camera->setPostDrawCallback(new VRCallback(left_texture.get(),-1));

                osg::View::Slave& left_slave = m_pView->getSlave(m_pView->getNumSlaves()-1);
                left_slave._updateSlaveCallback =  new VRSlaveCallback(-1.);

                m_listVRCamera.push_back(left_camera);
            }

            /// 右眼看到的
            {
                osg::ref_ptr<osg::Texture2D> right_texture = new osg::Texture2D;

                right_texture->setTextureSize(m_nVrWidth, m_nVrHeight);
                right_texture->setInternalFormat(GL_RGBA);
                right_texture->setFilter(osg::Texture::MIN_FILTER,osg::Texture::LINEAR);
                right_texture->setFilter(osg::Texture::MAG_FILTER,osg::Texture::LINEAR);
                right_texture->setWrap(osg::Texture::WRAP_S,osg::Texture::CLAMP_TO_EDGE);
                right_texture->setWrap(osg::Texture::WRAP_T,osg::Texture::CLAMP_TO_EDGE);
                osg::ref_ptr<osg::Camera> right_camera = m_pView->assignRenderToTextureCamera(gc,m_nVrWidth, m_nVrHeight,right_texture);
                right_camera->setRenderOrder(osg::Camera::NESTED_RENDER, 1);
                right_camera->setPostDrawCallback(new VRCallback(right_texture.get(),1));

                osg::View::Slave& right_slave = m_pView->getSlave(m_pView->getNumSlaves()-1);
                right_slave._updateSlaveCallback =  new VRSlaveCallback(1.);

                m_listVRCamera.push_back(right_camera);
            }
        }
        else
        {
            if(m_listVRCamera.size() > 0)
            {
                for(auto one : m_listVRCamera)
                {
                    m_pView->removeSlave(m_pView->findSlaveIndexForCamera(one));
                }
                m_listVRCamera.clear();
            }
        }
        m_bVRStatusChanged=false;
    }

    if(m_bOpenVR)
    {
        vr::VRCompositor()->SetTrackingSpace(vr::TrackingUniverseSeated);

        vr::TrackedDevicePose_t poses[vr::k_unMaxTrackedDeviceCount];
        for (int i = 0; i < vr::k_unMaxTrackedDeviceCount; ++i) poses[i].bPoseIsValid = false;
        vr::VRCompositor()->WaitGetPoses(poses, vr::k_unMaxTrackedDeviceCount, NULL, 0);
    }
#endif
    /// home视点更改
    if(m_bHomePointChanged)
    {
        if(m_p2DEarthManipulator.valid())
        {
            m_p2DEarthManipulator->InitHomePoint(m_stHomePoint);
        }
        if(m_p3DEarthManipulator.valid())
        {
            m_p3DEarthManipulator->InitHomePoint(m_stHomePoint);
        }
        if(m_emType == View_Osg && m_pSelfManipulator.valid())
        {
            ApplyOrbitViewPoint(m_pSelfManipulator.get(),m_stHomePoint);
        }

        m_bHomePointChanged=false;
    }

    bool updateTrackViewPoint=false;
    /// 更新跟踪节点
    const TrackTarget target=m_frameTrackTarget;
    const std::size_t trackRevision=m_frameTrackRevision;
    const bool appliedTargetExpired=m_pTrackManipulator.valid() &&
            (m_appliedTrackLifetime.expired() || !target.node.valid());
    const bool targetChanged=trackRevision != m_appliedTrackRevision ||
            appliedTargetExpired;
    if(targetChanged || m_bTrackPathRefresh)
    {
        m_bTrackPathRefresh=false;
        // 只在当前帧临时保活 OSG 节点，不保活业务对象。
        osg::ref_ptr<osg::Node> node;
        if(!target.lifetime.expired())
        {
            target.node.lock(node);
        }
        if(node.valid())
        {
            if(targetChanged)
            {
                if(m_emType != View_Node)
                {
                    // 普通视角独立留存，跟踪期间的发布和调整不覆盖它。
                    if(!m_bViewPointChanged)
                    {
                        switch(m_emType)
                        {
                        case View_2DMap:
                            m_bViewPointChanged=UpdateViewPoint(m_p2DEarthManipulator.get());
                            break;
                        case View_3DMap:
                            m_bViewPointChanged=UpdateViewPoint(m_p3DEarthManipulator.get());
                            break;
                        case View_Osg:
                            if(m_pSelfManipulator.valid())
                            {
                                UpdateViewPoint(m_pSelfManipulator.get(),m_stViewPoint);
                                m_bViewPointChanged=true;
                            }
                            break;
                        default:
                            break;
                        }
                    }
                    m_emPreType=m_emType;
                }
                if(!m_pTrackManipulator.valid())
                {
                    m_pTrackManipulator=new osgGA::NodeTrackerManipulator;
                    m_pTrackManipulator->setDistance(m_stViewPoint.fDistance);
                }
                else
                {
                    m_pTrackManipulator->setRotationMode(
                                osgGA::NodeTrackerManipulator::ELEVATION_AZIM);
                }
                m_emType=View_Node;
                m_pView->setCameraManipulator(m_pTrackManipulator.get(),false);
                // View 安装时会传入场景节点，跟踪器只保留弱跟踪路径。
                m_pTrackManipulator->setNode(nullptr);
            }

            bool pathSelected=false;
            auto root=m_pView->getSceneData();
            auto map=m_pManipulatorMapNode.get();
            if(root && map)
            {
                const auto paths=node->getParentalNodePaths(root);
                for(const auto& path : paths)
                {
                    if(!path.empty() && path.front() == root &&
                       path.back() == node.get() &&
                       std::find(path.begin(),path.end(),map) != path.end())
                    {
                        m_pTrackManipulator->setTrackNodePath(path);
                        pathSelected=true;
                        break;
                    }
                }
            }
            if(!pathSelected)
            {
                m_pTrackManipulator->setTrackNode(node.get());
            }
            m_appliedTrackLifetime=target.lifetime;
        }
        else
        {
            if(m_pTrackManipulator.valid())
            {
                m_pTrackManipulator->setTrackNodePath(osg::NodePath{});
                m_pTrackManipulator->setNode(nullptr);
                m_pTrackManipulator=nullptr;
            }
            m_appliedTrackLifetime.reset();
            if(m_emType == View_Node)
            {
                // 经统一地图入口恢复，使用最新地图身份与维度。
                // 此时跟踪器已释放，入口会实际安装对应操作器。
                ViewPointTypeChanged(m_emPreType,ReadMapState(m_pSceneGraph->GetMap()));
            }
        }
        // 不改写待消费登记，帧中到达的新 Setter 留到下一帧生效。
        m_appliedTrackRevision=trackRevision;
        if(targetChanged || !node.valid())
        {
            updateTrackViewPoint=true;
        }
    }

    if(m_emType == View_Node && m_pTrackManipulator.valid())
    {
        if(m_bTrackViewPointPending || updateTrackViewPoint)
        {
            m_pTrackManipulator->setDistance(m_stTrackViewPoint.fDistance);
            m_pTrackManipulator->setHeading(
                        osg::DegreesToRadians(static_cast<double>(m_stTrackViewPoint.fAzimuth)));
            m_pTrackManipulator->setElevation(
                        osg::DegreesToRadians(static_cast<double>(m_stTrackViewPoint.fElev)));
            m_bTrackViewPointPending=false;
        }
    }

    if((m_emType == View_2DMap || m_emType == View_3DMap) &&
       (m_bViewPointRequestExplicit || m_bHomeRequested))
    {
        m_bSavedMapViewPoint=false;
    }

    if(m_emType == View_Osg && m_bHomeRequested)
    {
        if(m_bViewPointChanged && !m_bHomeAfterViewPoint)
        {
            // 普通模式下，后发的显式视角取消尚未执行的 Home。
            m_bHomeRequested=false;
        }
        else if(m_bHomePointExplicit)
        {
            // 显式 Home 复用普通视角应用及重试路径，不依赖 OSG 自动边界。
            m_stViewPoint=m_stHomePoint;
            m_dTimes=0.;
            m_bViewPointChanged=true;
            m_bHomeRequested=false;
        }
    }

    /// 普通视角只交给普通操作器；跟踪期间及操作器尚未就绪时保留重试。
    if(m_bViewPointChanged && m_emType != View_Node)
    {
        bool applied=false;
        switch(m_emType)
        {
        case View_3DMap:
            if(m_p3DEarthManipulator.valid())
            {
                m_p3DEarthManipulator->SetViewPoint(m_stViewPoint,m_dTimes);
                applied=true;
            }
            break;
        case View_2DMap:
            if(m_p2DEarthManipulator.valid())
            {
                m_p2DEarthManipulator->SetViewPoint(m_stViewPoint,m_dTimes);
                applied=true;
            }
            break;
        case View_Osg:
            if(m_pSelfManipulator.valid())
            {
                ApplyOrbitViewPoint(m_pSelfManipulator.get(),m_stViewPoint);
                applied=true;
            }
            break;
        default:
            break;
        }
        if(applied)
        {
            m_bViewPointChanged=false;
            m_bViewPointRequestExplicit=false;
            m_appliedViewPointRevision=m_frameViewPointRevision;
        }
    }

    /// 更新投影方式
    UpdateProjection();

    /// 背景颜色修改
    if(m_bBackColor)
    {
        m_pView->getCamera()->setClearColor(osg::Vec4(m_stBackColor.fR,m_stBackColor.fG,m_stBackColor.fB,m_stBackColor.fA));
        m_bBackColor = false;
    }

    if(m_bHomeRequested)
    {
        /// 在消费时获取当前操作器，避免排队的 Home 操作持有已换出的地图。
        auto manipulator=m_pView->getCameraManipulator();
        if(manipulator &&
           (m_emType == View_Osg ||
            (m_emType == View_Node && m_pTrackManipulator.valid()) ||
            (m_emType == View_2DMap && m_p2DEarthManipulator.valid()) ||
            (m_emType == View_3DMap && m_p3DEarthManipulator.valid())))
        {
            manipulator->home(0.0);
            m_bHomeRequested=false;
        }
    }

    SceneViewPoint point;
    bool publish=false;
    switch(m_emType)
    {
    case View_2DMap:
        publish=UpdateViewPoint(m_p2DEarthManipulator.get(),point);
        break;
    case View_3DMap:
        publish=UpdateViewPoint(m_p3DEarthManipulator.get(),point);
        break;
    case View_Osg:
        if(m_pSelfManipulator.valid())
        {
            UpdateViewPoint(m_pSelfManipulator.get(),point);
            publish=true;
        }
        break;
    case View_Node:
        if(m_pTrackManipulator.valid())
        {
            UpdateViewPoint(m_pTrackManipulator.get(),point);
            publish=true;
        }
        break;
    default:
        break;
    }
    {
        std::lock_guard<std::mutex> lock(m_trackMutex);
        if(publish)
        {
            m_stPublishedViewPoint=point;
        }
        // 只确认本帧实际处理的版本，不覆盖帧中到达的新请求。
        m_publishedViewPointRevision=m_appliedViewPointRevision;
    }
    m_bInFrame=false;
}

void QtViewPort::RestoreMapViewPoint()
{
    if(!m_bSavedMapViewPoint ||
       (m_emType != View_2DMap && m_emType != View_3DMap))
    {
        return;
    }
    bool pendingRequest;
    {
        std::lock_guard<std::mutex> lock(m_trackMutex);
        pendingRequest=m_requests.viewPointChanged || m_requests.homeRequested;
    }
    if(pendingRequest || m_bViewPointRequestExplicit || m_bHomeRequested)
    {
        m_bSavedMapViewPoint=false;
        return;
    }
    auto manipulator=m_emType == View_2DMap ?
                m_p2DEarthManipulator.get() : m_p3DEarthManipulator.get();
    if(!manipulator)
    {
        return;
    }

    /// 场景地形更新完成后仅恢复一次；跟踪退出的自动标志不是显式指令。
    manipulator->SetViewPoint(m_savedMapViewPoint,0.);
    m_stViewPoint=m_savedMapViewPoint;
    m_bSavedMapViewPoint=false;
    m_bViewPointChanged=false;
    m_bViewPointRequestExplicit=false;
    m_appliedViewPointRevision=m_frameViewPointRevision;
}

void QtViewPort::UpdateProjection()
{
    double dAcesip{1.0},dWidth{C_WINDOW_WIDTH},dHight{C_WINDOW_HEIGHT};
    auto pViewport=m_pView->getCamera()->getViewport();
    if(m_bUpdateViewPort && m_stViewPort.IsValid())
    {
        dWidth = m_stViewPort.nWidth;
        dHight = m_stViewPort.nHeight;
    }
    else if(pViewport && pViewport->width() > 0 && pViewport->height() > 0)
    {
        dWidth=pViewport->width();
        dHight=pViewport->height();
    }
    else if(m_stViewPort.IsValid())
    {
        dWidth=m_stViewPort.nWidth;
        dHight=m_stViewPort.nHeight;
    }
    // 窗口也可能直接调整相机视口，尺寸缓存必须属于当前视口。
    if(!m_bUpdateProject &&
       dWidth == m_dProjectionWidth && dHight == m_dProjectionHeight)
    {
        return;
    }
    dAcesip=dWidth/dHight;
    switch (m_emProjectType)
    {
    case Ortho:
        m_pView->getCamera()->setProjectionMatrixAsOrtho2D(-dWidth/2,dWidth/2,-dHight/2,dHight/2);
        break;
    case Perspective:
        m_pView->getCamera()->setProjectionMatrixAsPerspective(45,dAcesip,0.01,100.);
        break;
    }
    m_dProjectionWidth=dWidth;
    m_dProjectionHeight=dHight;
    m_bUpdateProject = false;
}

void QtViewPort::HomeViewPoint()
{
    std::lock_guard<std::mutex> lock(m_trackMutex);
    m_requests.homeRequested=true;
    m_requests.homeAfterViewPoint=true;
}

bool QtViewPort::SubMessage(IViewPortMessageObserver *pObserver)
{
    return m_pAllOserver.Add(pObserver);
}

bool QtViewPort::UnSubMessage(IViewPortMessageObserver *pObserver)
{
    return m_pAllOserver.Remove(pObserver);
}

/// 开始截图
void QtViewPort::BeginCapture()
{
    std::lock_guard<std::mutex> lock(m_trackMutex);
    if(!m_requests.captureRequested)
    {
        m_requests.captureRequested=true;
        m_requests.captureChanged=true;
    }
}

/// 停止截图
void QtViewPort::EndCapture()
{
    std::lock_guard<std::mutex> lock(m_trackMutex);
    if(m_requests.captureRequested)
    {
        m_requests.captureRequested=false;
        m_requests.captureChanged=true;
    }
}

void QtViewPort::BeginAvoidDrag()
{
    std::lock_guard<std::mutex> lock(m_trackMutex);
    if(!m_requests.avoidDrag)
    {
        m_requests.avoidDrag=true;
        m_requests.avoidDragChanged=true;
    }
}

void QtViewPort::EndAvoidDrag()
{
    std::lock_guard<std::mutex> lock(m_trackMutex);
    if(m_requests.avoidDrag)
    {
        m_requests.avoidDrag=false;
        m_requests.avoidDragChanged=true;
    }
}

void QtViewPort::SetLockView(bool bLock)
{
    std::lock_guard<std::mutex> lock(m_trackMutex);
    m_requests.lockView=bLock;
    m_requests.lockViewChanged=true;
}

#ifdef NEED_VR

/// 显示到VR上
bool QtViewPort::ShowOnVR()
{
    if(m_bOpenVR)
    {
        return(false);
    }

    /// 加载运行时
    vr::EVRInitError vrError = vr::VRInitError_None;
    m_pHMD = vr::VR_Init( &vrError,vr::VRApplication_Scene);

    if(vr::VRInitError_None != vrError)
    {
        OSG_WARN<<"VR_Init error: "
                <<vr::VR_GetVRInitErrorAsEnglishDescription(vrError)
                <<std::endl;
        return(false);
    }

    OSG_WARN<<"VR Init "
            << GetTrackedDeviceString(vr::k_unTrackedDeviceIndex_Hmd, vr::Prop_TrackingSystemName_String)
            << " "
            << GetTrackedDeviceString( vr::k_unTrackedDeviceIndex_Hmd, vr::Prop_SerialNumber_String)
            <<std::endl;

    m_pHMD->GetRecommendedRenderTargetSize(&m_nVrWidth,&m_nVrHeight);

    OSG_WARN<<m_nVrWidth<<'\t'<<m_nVrWidth<<std::endl;
    if (!vr::VRCompositor())
    {
        OSG_WARN<<"Compositor initialization failed"
                <<std::endl;

        ShutDownVR();
        return(false);
    }

    m_bOpenVR = true;
    m_bVRStatusChanged = true;

    return(true);
}

/// 关闭VR
bool QtViewPort::ShutDownVR()
{
    if(nullptr !=m_pHMD)
    {
        vr::VR_Shutdown();
        m_pHMD = nullptr;
        OSG_WARN<<"VR Close"<<std::endl;
    }

    m_bOpenVR = false;
    m_bVRStatusChanged = true;

    return(true);
}

/// 获取设备信息
std::string QtViewPort::GetTrackedDeviceString(vr::TrackedDeviceIndex_t unDevice, vr::TrackedDeviceProperty prop, vr::TrackedPropertyError *peError)
{
    uint32_t unRequiredBufferLen = vr::VRSystem()->GetStringTrackedDeviceProperty( unDevice, prop, NULL, 0, peError );
    if(0 == unRequiredBufferLen)
    {
        return "";
    }

    char *pchBuffer = new char[ unRequiredBufferLen ];
    unRequiredBufferLen = vr::VRSystem()->GetStringTrackedDeviceProperty( unDevice, prop, pchBuffer, unRequiredBufferLen, peError );
    std::string sResult = pchBuffer;
    delete [] pchBuffer;
    return sResult;
}

#endif

/// 视点位置
void QtViewPort::EyePos(double dX, double dY, double dZ)
{
    DeliverPosition(m_pAllOserver.Snapshot(),
                    &IViewPortMessageObserver::EypePos,dX,dY,dZ);
}

/// 查看的位置
void QtViewPort::LookDir(double dX, double dY, double dZ)
{
    DeliverPosition(m_pAllOserver.Snapshot(),
                    &IViewPortMessageObserver::LookDir,dX,dY,dZ);
}

void QtViewPort::QueuePosition(PositionMessage message,double dX,double dY,double dZ)
{
    const auto observers = m_pAllOserver.Snapshot();
    QMetaObject::invokeMethod(this,[observers,message,dX,dY,dZ]()
    {
        DeliverPosition(observers,message,dX,dY,dZ);
    },Qt::QueuedConnection);
}

void QtViewPort::DeliverPosition(
    const ObserverList<IViewPortMessageObserver>::Batch& observers,
    PositionMessage message,double dX,double dY,double dZ)
{
    ScenePos position;
    position.dX = dX;
    position.dY = dY;
    position.dZ = dZ;
    observers.Notify([&position,message](IViewPortMessageObserver* observer)
    {
        (observer->*message)(position);
    });
}

void QtViewPort::CaptureImage(int nWidht, int nHeight, int nSize, QByteArray info)
{
    DeliverCaptureImage(nWidht,nHeight,nSize,info,m_pAllOserver.Snapshot());
}

void QtViewPort::DeliverCaptureImage(
    int nWidht,int nHeight,int nSize,const QByteArray& info,
    const ObserverList<IViewPortMessageObserver>::Batch& observers)
{
    const int maxDimension=(std::numeric_limits<unsigned short>::max)();
    if(nWidht <= 0 || nHeight <= 0 || nWidht > maxDimension || nHeight > maxDimension)
    {
        return;
    }
    const size_t size=static_cast<size_t>(nWidht)*static_cast<size_t>(nHeight)*4;
    if(size > static_cast<size_t>((std::numeric_limits<int>::max)()) ||
       nSize != static_cast<int>(size) || info.size() != nSize)
    {
        return;
    }

    RGBAData data;
    data.unWidth=static_cast<unsigned short>(nWidht);
    data.unHeight=static_cast<unsigned short>(nHeight);
    data.unDataSize=static_cast<unsigned int>(size);
    data.pRGBAData=new unsigned char[size];
    memcpy(data.pRGBAData,info.constData(),size);
    observers.Notify([&data](IViewPortMessageObserver* observer)
    {
        observer->CaptureImage(&data);
    });
}

/// 移除从相机
void QtViewPort::RemoveSlave()
{
    if(m_listStereoCamera.size() > 0)
    {
        m_pView->getCamera()->setGraphicsContext(m_listStereoCamera.front()->getGraphicsContext());
        for(auto one : m_listStereoCamera)
        {
            m_pView->removeSlave(m_pView->findSlaveIndexForCamera(one));
        }
        m_listStereoCamera.clear();
    }
}

bool QtViewPort::UpdateViewPoint(CMyEarthManipulator *pEarthManipulator)
{
    return UpdateViewPoint(pEarthManipulator,m_stViewPoint);
}

bool QtViewPort::UpdateViewPoint(CMyEarthManipulator *pEarthManipulator,SceneViewPoint& point)
{
    if(!pEarthManipulator)
    {
        return false;
    }
    auto ViewPoint = pEarthManipulator->getViewpoint();
    if(!ViewPoint.focalPoint().isSet() || !ViewPoint.focalPoint()->isValid() ||
       !ViewPoint.heading().isSet() || !ViewPoint.pitch().isSet() ||
       !ViewPoint.range().isSet() || !ViewPoint.focalPoint()->makeGeographic())
    {
        return false;
    }
    point.fAzimuth = ViewPoint.heading()->as(osgEarth::Units::DEGREES);
    point.fElev = -ViewPoint.pitch()->as(osgEarth::Units::DEGREES);
    point.fDistance=ViewPoint.range()->as(osgEarth::Units::METERS);
    point.stPos.dX = ViewPoint.focalPoint()->x();
    point.stPos.dY = ViewPoint.focalPoint()->y();
    point.stPos.dZ = ViewPoint.focalPoint()->z();
    return true;
}

void QtViewPort::UpdateViewPoint(osgGA::OrbitManipulator *pManipulator,SceneViewPoint& point)
{
    if(!pManipulator)
    {
        return;
    }
    const osg::Vec3d& rCenter = pManipulator->getCenter();
    point.stPos.dX = rCenter.x();
    point.stPos.dY = rCenter.y();
    point.stPos.dZ = rCenter.z();
    point.fAzimuth = osg::RadiansToDegrees(pManipulator->getHeading());
    // 操作器读回的俯仰与外部请求约定相反，保留合法的负俯仰。
    point.fElev = -osg::RadiansToDegrees(pManipulator->getElevation());
    point.fDistance = pManipulator->getDistance();
}

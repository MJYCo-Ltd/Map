#include <osgViewer/View>
#include <osg/MatrixTransform>
#include <osgUtil/IntersectionVisitor>
#include <osgUtil/LineSegmentIntersector>
#include <algorithm>
#include <cassert>
#include <chrono>
#include <utility>
#include <osg/Timer>
#include <osgEarth/Version>
#include <osgEarth/Terrain>
#include <osgEarth/Lighting>
#include <osgEarth/GLUtils>
#include <osgEarth/LogarithmicDepthBuffer>
#include <osgEarth/EarthManipulator>
#include <osgEarth/TMS>
#include <osgEarth/GDAL>
#include <osgEarth/OGRFeatureSource>
#include <osgEarth/FeatureImageLayer>
#include <osgEarth/Threading>

#include <GisMath/GisMath.h>
#include <Satellite/Date.h>
#include <Satellite/CoorSys.h>

#include <Inner/IRender.h>
#include <Inner/ILoadResource.h>
#include <Inner/IOsgSceneNode.h>
#include <Inner/IOsgViewPoint.h>
#include <Inner/OsgExtern/OsgExtern.h>
#include <Inner/OsgExtern/IOsgMapSceneNode.h>
#include <SceneGraph/IWindow.h>
#include <SceneGraph/IViewPort.h>
#include <ISceneCore.h>
#include <Plot/Map/IMapObserver.h>

#include "SpaceEnv.h"
#include "Atmosphere.h"
#include "Map.h"
#include "MapLayer.h"
#include "MapModelLayer.h"

namespace
{
using CreateChildMetrics = decltype(
    osgEarth::Threading::JobArena::get("oe.rex.createchild")->metrics());

CreateChildMetrics GetCreateChildMetrics()
{
    // 仅已挂接过地图的路径调用；静态对象只保存指标，不保存地图。
    static const auto metrics =
            osgEarth::Threading::JobArena::get("oe.rex.createchild")->metrics();
    return metrics;
}

bool CreateChildJobsBusy(const CreateChildMetrics& metrics)
{
    // SDK 先增加 running 再减少 pending，读取顺序不能颠倒。
    const auto pending = metrics->numJobsPending.load();
    const auto running = metrics->numJobsRunning.load();
    return pending != 0 || running != 0;
}

struct RetiredMap
{
    osg::ref_ptr<osgEarth::MapNode> node;
    osg::ref_ptr<osg::Node> root;
};

struct RetiredMapQueue
{
    CreateChildMetrics metrics{GetCreateChildMetrics()};
    std::mutex mutex;
    std::vector<std::shared_ptr<RetiredMap>> maps;
    bool checkScheduled{false};
    unsigned delayMs{4};
};

std::shared_ptr<RetiredMapQueue> GetRetiredMapQueue()
{
    static const auto queue = std::make_shared<RetiredMapQueue>();
    return queue;
}

std::weak_ptr<void> CollectRetiredMaps(
        const std::shared_ptr<RetiredMapQueue>& queue,
        osgEarth::MapNode* node,osg::Node* root,bool scheduledCheck);

void ScheduleRetiredMapCheck(const std::shared_ptr<RetiredMapQueue>& queue,
                            unsigned delayMs)
{
    static const bool configured = []()
    {
        osgEarth::Threading::JobArena::setConcurrency("plot.map.retirement",1);
        return true;
    }();
    (void)configured;

    osgEarth::Threading::Job job;
    job.setArena("plot.map.retirement");
    job.dispatch([queue,delayMs](osgEarth::Threading::Cancelable*)
    {
        // 每个任务有限等待后退出；不占用公共池或 REX，也不持有场景对象。
        std::this_thread::sleep_for(std::chrono::milliseconds(delayMs));
        CollectRetiredMaps(queue,nullptr,nullptr,true);
    });
}

std::weak_ptr<void> CollectRetiredMaps(
        const std::shared_ptr<RetiredMapQueue>& queue,
        osgEarth::MapNode* node,osg::Node* root,bool scheduledCheck)
{
    std::weak_ptr<void> lifetime;
    std::vector<std::shared_ptr<RetiredMap>> released;
    bool schedule = false;
    unsigned delayMs = 4;
    {
        std::lock_guard<std::mutex> lock(queue->mutex);
        if(scheduledCheck)
        {
            queue->checkScheduled = false;
        }
        if(node != nullptr)
        {
            for(const auto& map : queue->maps)
            {
                if(map->node.get() == node)
                {
                    lifetime = map;
                    break;
                }
            }
            if(lifetime.expired())
            {
                auto map = std::make_shared<RetiredMap>();
                map->node = node;
                map->root = root != nullptr ? root : node;
                lifetime = map;
                queue->maps.push_back(map);
            }
        }
        if(!queue->maps.empty())
        {
            // 检查与摘批共用登记锁，检查期间新增的退役地图不能混入空闲批。
            if(!CreateChildJobsBusy(queue->metrics))
            {
                released.swap(queue->maps);
                queue->delayMs = 4;
            }
            else if(!queue->checkScheduled)
            {
                queue->checkScheduled = true;
                schedule = true;
                delayMs = queue->delayMs;
                queue->delayMs = std::min(queue->delayMs * 2,100u);
            }
        }
    }
    // 析构地图可能触发回调，必须在登记锁外释放。
    released.clear();
    if(schedule)
    {
        ScheduleRetiredMapCheck(queue,delayMs);
    }
    return lifetime;
}
}

/// 析构函数
CMap::~CMap()
{
    CMap::PrepareForRemoval();
}

OsgMapState CMap::CurrentMapState() const
{
    std::lock_guard<std::mutex> lock(m_stateMutex);
    return m_state;
}

void CMap::RetireMap(osgEarth::MapNode* node,osg::Node* root)
{
    if(node == nullptr)
    {
        return;
    }
    const auto lifetime = CollectRetiredMaps(GetRetiredMapQueue(),node,root,false);
    m_retiredMaps.erase(std::remove_if(m_retiredMaps.begin(),m_retiredMaps.end(),
        [](const std::weak_ptr<void>& map)
        {
            return map.expired();
        }),m_retiredMaps.end());
    if(lifetime.expired())
    {
        return;
    }
    for(const auto& map : m_retiredMaps)
    {
        if(!map.owner_before(lifetime) && !lifetime.owner_before(map))
        {
            return;
        }
    }
    m_retiredMaps.push_back(lifetime);
}

void CMap::PrepareForRemoval()
{
    if(m_bRemovalPrepared)
    {
        return;
    }

    // 等待观察者回调时不持有地图业务锁。
    m_setObserver.Close();

    OsgMapState state;
    osg::ref_ptr<osg::Node> root;
    bool wasAttached = false;
    {
        std::lock_guard<std::mutex> lock(m_stateMutex);
        state = m_state;
        root = m_stateRoot;
        wasAttached = m_mapAttached;
        m_acceptRequests = false;
        m_hasCandidate = false;
        m_candidate = OsgMapState{};
        m_candidateRoot = nullptr;
        m_pendingMouse.clear();
    }

    if(m_pSubscribedWindow != nullptr)
    {
        m_pSubscribedWindow->UnSubMessage(this);
        m_pSubscribedWindow = nullptr;
    }

    // 地图仅在场景渲染和 OSG 线程停止后清理，私有节点也先全部退役。
    if(m_pSpaceEnv != nullptr)
    {
        const bool retired = m_pSpaceEnv->Retire();
        assert(retired);
        (void)retired;
    }
    {
        std::lock_guard<std::recursive_mutex> lock(m_layerMutex);
        for(auto& one : m_userLayers)
        {
            const bool retired = one.second->GetModelLayer()->Retire();
            assert(retired);
            (void)retired;
        }
    }

    if(m_pSpaceEnv != nullptr)
    {
        m_pSpaceEnv->PrepareForRemoval();
        delete m_pSpaceEnv;
        m_pSpaceEnv = nullptr;
    }
    if(m_pAtmosphere != nullptr)
    {
        // 椭球由工厂管理，只释放本地图的长期持有约束。
        if(m_pAtmosphere->m_pEllipsoid != nullptr)
        {
            m_pAtmosphere->m_pEllipsoid->AsOsgSceneNode()->SetCanDelete(true);
            m_pAtmosphere->m_pEllipsoid = nullptr;
        }
        delete m_pAtmosphere;
        m_pAtmosphere = nullptr;
    }
    CMap::ClearLayers();
    {
        std::lock_guard<std::recursive_mutex> lock(m_layerMutex);
        m_pendingLayerVisibility.clear();
    }

    if(state.node.valid())
    {
        if(m_bInstelld)
        {
            m_logDepthBuffer.uninstall(state.node.get());
            m_bInstelld = false;
        }
        for(const auto& layer : m_attachedLayers)
        {
            state.node->getMap()->removeLayer(layer.get());
        }
        // 仅通过下方自有父组解绑地图，不能用通用清空操作破坏 MapNode 的内部子树。
    }
    m_attachedLayers.clear();
    if(m_p3DRoot.valid())
    {
        m_p3DRoot->removeChildren(0,m_p3DRoot->getNumChildren());
    }
    if(m_pNoTran2DMapNode.valid())
    {
        m_pNoTran2DMapNode->removeChildren(0,m_pNoTran2DMapNode->getNumChildren());
    }
    if(m_pLeftTran.valid())
    {
        m_pLeftTran->removeChildren(0,m_pLeftTran->getNumChildren());
    }
    if(m_pRightTran.valid())
    {
        m_pRightTran->removeChildren(0,m_pRightTran->getNumChildren());
    }
    {
        std::lock_guard<std::mutex> lock(m_stateMutex);
        m_state = OsgMapState{};
        m_stateRoot = nullptr;
        m_mapAttached = false;
    }

    ImplSceneGroup<IMap>::PrepareForRemoval();

    // 用户层和父组已解绑；关闭时当前地图不受换图数量上限约束。
    if(wasAttached)
    {
        RetireMap(state.node.get(),root.get());
    }
    m_retiredMaps.clear();
}

/// 初始化地图路径
bool CMap::LoadUserMap(const std::string &sFileName, bool bRef, bool bRefresh)
{
    if(sFileName.empty() || std::this_thread::get_id() != m_ownerThread)
    {
        return false;
    }
    std::string sRealFileName = sFileName;
    if(bRef)
    {
        const std::string base = GetDataPath();
        if(base.empty())
        {
            return false;
        }
        sRealFileName = base + sFileName;
    }
    return LoadMap(MAP_USER,sRealFileName,bRefresh);
}

/// 订阅消息
void CMap::SubMessage(IMapMessageObserver *pMsgObr)
{
    m_setObserver.Add(pMsgObr);
}

/// 取消订阅
void CMap::UnSubMessage(IMapMessageObserver *pMsgObr)
{
    m_setObserver.Remove(pMsgObr);
}

/// 坐标转换
bool CMap::ConvertCoord(int &fX, int &fY, ScenePos &geoPos, short TranType)
{
    const auto state = CurrentMapState();
    osg::ref_ptr<osgViewer::View> view;
    if(!state.node.valid() || !state.srs.valid() || !m_pView.lock(view) ||
       view->getCamera() == nullptr)
    {
        return false;
    }
    const osg::Viewport* pViewPort = view->getCamera()->getViewport();
    if(pViewPort == nullptr)
    {
        return false;
    }
    float local_x = static_cast<float>(fX);
    float local_y = static_cast<float>(pViewPort->height() - fY);
    const osg::Camera* camera = view->getCameraContainingPosition(
                fX,local_y,local_x,local_y);
    if(camera == nullptr)
    {
        camera = view->getCamera();
        local_x = static_cast<float>(fX);
        local_y = static_cast<float>(pViewPort->height() - fY);
    }
    pViewPort = camera->getViewport();
    if(pViewPort == nullptr || pViewPort->width() <= 0 || pViewPort->height() <= 0)
    {
        return false;
    }
    if(0 == TranType)
    {
        if(state.Is3D())
        {
            osg::Vec3d vStartVertex,vCenter,vUp;
            osg::Matrixd matrix,inverse;
            const auto paths = state.node->getParentalNodePaths();
            if(!paths.empty())
            {
                matrix = osg::computeLocalToWorld(paths.front());
            }
            matrix.postMult(camera->getViewMatrix());
            matrix.postMult(camera->getProjectionMatrix());
            matrix.postMult(pViewPort->computeWindowMatrix());
            if(!inverse.invert(matrix))
            {
                return false;
            }
            camera->getViewMatrixAsLookAt(vStartVertex,vCenter,vUp);
            osg::ref_ptr<osgUtil::LineSegmentIntersector> picker =
                    new osgUtil::LineSegmentIntersector(
                        osgUtil::Intersector::MODEL,vStartVertex,
                        osg::Vec3d(local_x,local_y,1.) * inverse);
            picker->setIntersectionLimit(osgUtil::Intersector::LIMIT_NEAREST);
            osgUtil::IntersectionVisitor iv(picker.get());
            iv.setTraversalMask(PICK_MASK);
            state.node->accept(iv);
            if(picker->containsIntersections())
            {
                osgEarth::GeoPoint geoPoint;
                if(!geoPoint.fromWorld(state.srs.get(),
                        picker->getIntersections().begin()->getWorldIntersectPoint()))
                {
                    return false;
                }
                geoPoint.makeGeographic();
                geoPos.dX = geoPoint.x();
                geoPos.dY = geoPoint.y();
                geoPos.dZ = geoPoint.z();
                return true;
            }
            return false;
        }
        else
        {
            double left,right,bottom,top,nearPlane,farPlane;
            auto pEarthManipulator =
                    dynamic_cast<osgEarth::Util::EarthManipulator*>(view->getCameraManipulator());
            if(pEarthManipulator == nullptr ||
               !camera->getProjectionMatrixAsOrtho(left,right,bottom,top,nearPlane,farPlane) ||
               !pEarthManipulator->getViewpoint().focalPoint().isSet())
            {
                return false;
            }
            const double dHafX = (right-left)*0.5;
            const double dHafY = (top-bottom)*0.5;
            osgEarth::GeoPoint geoPoint = pEarthManipulator->getViewpoint().focalPoint().get();
            geoPoint.x() += (local_x*2/pViewPort->width()-1)*dHafX;
            geoPoint.y() += (local_y*2/pViewPort->height()-1)*dHafY;
            const auto extent = state.node->getMap()->getProfile()->getExtent();
            if(geoPoint.x() > extent.xMax())
            {
                geoPoint.x() -= extent.width();
            }
            if(geoPoint.x() < extent.xMin())
            {
                geoPoint.x() += extent.width();
            }
            geoPoint.makeGeographic();
            geoPos.dX = geoPoint.x();
            geoPos.dY = geoPoint.y();
            geoPos.dZ = 0;
            return true;
        }
    }
    else if(1==TranType)
    {
        if(state.Is3D())
        {
            osg::Vec3d world;
            osgEarth::GeoPoint geoPoint(IOsgMapSceneNode::s_pWGS84,geoPos.dX,geoPos.dY,geoPos.dZ),geoOut;

            if(geoPoint.transform(state.srs.get(),geoOut) &&
                state.srs->transformToWorld(osg::Vec3d(geoOut.x(),geoOut.y(),geoOut.z()),world))
            {
                osg::Matrixd _MVPW = camera->getViewMatrix() * camera->getProjectionMatrix()
                                     * camera->getViewport()->computeWindowMatrix();

                osg::Vec3d scrennPos = world * _MVPW;
                fX = scrennPos.x();
                fY = pViewPort->height() - scrennPos.y();
                return(true);
            }
            else
            {
                return(false);
            }
        }
    }

    return(false);
}

float CMap::GetHeight(float fLon, float fLat)
{
    const auto state = CurrentMapState();
    if(!state.terrain.valid())
    {
        return(0);
    }
    double dHeight = 0;
    state.terrain->getHeight(IOsgMapSceneNode::s_pWGS84,fLon,fLat,&dHeight);
    return(dHeight);
}

/// 获取所有的图层
MapLayers CMap::GetMapLayers() const
{
    std::lock_guard<std::recursive_mutex> lock(m_layerMutex);
    MapLayers tmpLayers;
    const auto state = CurrentMapState();
    if(state.node.valid())
    {
        osgEarth::LayerVector layers;
        state.node->getMap()->getLayers(layers);
        for(const auto& layer : layers)
        {
            // 自管模型层统一从业务表追加，排除已删除但尚未在帧入口解绑的层。
            if(layer.valid() && dynamic_cast<CMapModelLayer*>(layer.get()) == nullptr)
            {
                tmpLayers.push_back(layer->getName());
            }
        }
    }
    for(auto one : m_userLayers)
    {
        tmpLayers.push_back(one.first);
    }
    return(tmpLayers);
}

void CMap::addExternMapLayerLoadPath(int mtype, const std::string & spath)
{
    std::lock_guard<std::recursive_mutex> lock(m_layerMutex);
    const auto state = CurrentMapState();
    if(!state.node.valid() || spath.empty())
    {
        return;
    }
    if(mtype == 1)
    {
        osgEarth::TMSImageLayer* layer = new osgEarth::TMSImageLayer();
        layer->setURL(spath);
        layer->setName(spath);
        state.node->getMap()->addLayer(layer);
    }
    else if(mtype == 2)
    {
        osgEarth::GDALImageLayer* elev1 = new osgEarth::GDALImageLayer();
        elev1->setURL(spath);
        elev1->setName(spath);
        state.node->getMap()->addLayer(elev1);
    }
    else if(mtype == 3)
    {
        osgEarth::GDALElevationLayer* elev1 = new osgEarth::GDALElevationLayer();
        elev1->setURL(spath);
        elev1->setName(spath);
        state.node->getMap()->addLayer(elev1);
    }
    else if(mtype == 4)
    {
        osg::ref_ptr<osgEarth::OGRFeatureSource> features = new osgEarth::OGRFeatureSource();
        features->setURL(spath);
        features->setName("china");

        // -- 定义要素数据的样式:配置线符号化器：
        osgEarth::Style style;

        // -- 可见性
        osgEarth::RenderSymbol* rs = style.getOrCreate<osgEarth::RenderSymbol>();
        rs->depthTest() = false;

        // -- 贴地设置
        osgEarth::AltitudeSymbol* alt = style.getOrCreate<osgEarth::AltitudeSymbol>();
        alt->clamping() = alt->CLAMP_TO_TERRAIN;
        alt->technique() = alt->TECHNIQUE_DRAPE;

        osgEarth::LineSymbol* ls = style.getOrCreateSymbol<osgEarth::LineSymbol>();
        ls->stroke()->color() = osgEarth::Color::Yellow;
        ls->stroke()->width() = 2.0f;
        ls->tessellationSize()->set(10000, osgEarth::Units::KILOMETERS);
        osgEarth::FeatureImageLayer* layer = new osgEarth::FeatureImageLayer();
        layer->setFeatureSource(features);

        // -- 将style风格加载到图层中
        osgEarth::StyleSheet* sheet = new osgEarth::StyleSheet();
        sheet->addStyle(style);
        layer->setStyleSheet(sheet);
        state.node->getMap()->addLayer(layer);
    }
}

void CMap::removeExternMapLayer(const std::string& spth)
{
    std::lock_guard<std::recursive_mutex> lock(m_layerMutex);
    const auto state = CurrentMapState();
    if(!state.node.valid() || spth.empty())
    {
        return;
    }
    osgEarth::LayerVector layers;
    state.node->getMap()->getLayers(layers);
    for(auto it = layers.begin(); it != layers.end(); ++it)
    {
        if(osgEarth::Layer* layer = it->get())
        {
            bool rem = false;
            if(osgEarth::TMSImageLayer * tmsl = dynamic_cast<osgEarth::TMSImageLayer *>(layer))
            {
                if(tmsl->getURL() == osgEarth::URI(spth))
                {
                    rem = true;
                }
            }
            else if(osgEarth::GDALImageLayer * gdil = dynamic_cast<osgEarth::GDALImageLayer *>(layer))
            {
                if(gdil->getURL() == osgEarth::URI(spth))
                {
                    rem = true;
                }
            }
            else if(osgEarth::GDALElevationLayer * adel = dynamic_cast<osgEarth::GDALElevationLayer *>(layer))
            {
                if(adel->getURL() == osgEarth::URI(spth))
                {
                    rem = true;
                }
            }
            else if(osgEarth::FeatureImageLayer * fil = dynamic_cast<osgEarth::FeatureImageLayer *>(layer))
            {
                if(osgEarth::OGRFeatureSource * fs = dynamic_cast<osgEarth::OGRFeatureSource *>(fil->getFeatureSource()))
                {
                    if(fs->getURL() == osgEarth::URI(spth))
                    {
                        rem = true;
                    }
                }
            }
            if(rem)
            {
                m_pendingLayerVisibility.erase(
                    std::remove_if(m_pendingLayerVisibility.begin(),
                                   m_pendingLayerVisibility.end(),
                        [&state,layer](const LayerVisibilityRequest& request)
                        {
                            return request.map.get() == state.node.get() &&
                                   request.layer.get() == layer;
                        }),m_pendingLayerVisibility.end());
                state.node->getMap()->removeLayer(layer);
            }
        }
    }
}
/// 控制图层显隐
void CMap::SetLayerVisible(const std::string & sLayerName)
{
    RequestLayerVisibility(sLayerName,true,false);
}

void CMap::SetLayerVisible(const std::string& sLayerName,bool visible)
{
    RequestLayerVisibility(sLayerName,false,visible);
}

void CMap::RequestLayerVisibility(const std::string& name,bool toggle,bool visible)
{
    if(name.empty())
    {
        return;
    }
    std::lock_guard<std::recursive_mutex> lock(m_layerMutex);
    OsgMapState state;
    {
        std::lock_guard<std::mutex> stateLock(m_stateMutex);
        if(!m_acceptRequests)
        {
            return;
        }
        state = m_state;
    }
    const auto user = m_userLayers.find(name);
    if(user != m_userLayers.end())
    {
        if(toggle)
        {
            user->second->ToggleVisible();
        }
        else
        {
            user->second->SetVisible(visible);
        }
        return;
    }
    if(!state.node.valid())
    {
        return;
    }
    osgEarth::LayerVector layers;
    state.node->getMap()->getLayers(layers);
    for(const auto& layer : layers)
    {
        if(!layer.valid() || layer->getName() != name ||
           dynamic_cast<CMapModelLayer*>(layer.get()) != nullptr)
        {
            continue;
        }
        auto visibleLayer = dynamic_cast<osgEarth::VisibleLayer*>(layer.get());
        if(visibleLayer == nullptr)
        {
            continue;
        }
        for(auto& request : m_pendingLayerVisibility)
        {
            if(request.map.get() == state.node.get() &&
               request.layer.get() == visibleLayer)
            {
                request.visible = toggle ? !request.visible : visible;
                return;
            }
        }
        LayerVisibilityRequest request;
        request.map = state.node.get();
        request.layer = visibleLayer;
        request.visible = toggle ? !visibleLayer->getVisible() : visible;
        m_pendingLayerVisibility.push_back(request);
        return;
    }
}

/// 创建图层
IMapLayer *CMap::CreateLayer(const std::string & sLayerName)
{
    // 工厂和模型初始化仅允许在所属线程执行。
    if(std::this_thread::get_id() != m_ownerThread)
    {
        return nullptr;
    }
    std::unique_lock<std::recursive_mutex> lock(m_layerMutex);
    {
        std::lock_guard<std::mutex> stateLock(m_stateMutex);
        if(!m_acceptRequests || !m_initialized)
        {
            return nullptr;
        }
    }
    auto findOne = m_userLayers.find(sLayerName);
    if(m_userLayers.end() != findOne)
    {
        return(findOne->second);
    }
    else
    {
        CMapLayer* pLayer = new CMapLayer(sLayerName,m_pSceneGraph);
        m_userLayers[sLayerName] = pLayer;
        m_layersDirty = true;
        const auto state = CurrentMapState();
        pLayer->SetRenderOrder(state.node.valid() ? state.node->getMap()->getNumLayers() : 0);
        const std::string name = sLayerName;
        const auto lifetime = pLayer->GetLifetime();
        lock.unlock();

        /// 通知观察者
        m_setObserver.Notify([&name](IMapMessageObserver* observer)
        {
            observer->AddLayer(name);
        });

        lock.lock();
        auto current = m_userLayers.find(name);
        if(lifetime.expired() || current == m_userLayers.end())
        {
            return nullptr;
        }
        const auto currentLifetime = current->second->GetLifetime();
        return !lifetime.owner_before(currentLifetime) &&
               !currentLifetime.owner_before(lifetime) ? current->second : nullptr;
    }
}

/// 移除图层
bool CMap::RemoveLayer(IMapLayer *& pLayer)
{
    if(std::this_thread::get_id() != m_ownerThread)
    {
        return false;
    }
    std::unique_lock<std::recursive_mutex> lock(m_layerMutex);
    for(auto one = m_userLayers.begin();one != m_userLayers.end();++one)
    {
        if(one->second == pLayer)
        {
            const std::string name = one->first;
            if(!RemoveLayer(one))
            {
                return false;
            }
            pLayer=nullptr;
            lock.unlock();
            m_setObserver.Notify([&name](IMapMessageObserver* observer)
            {
                observer->RemoveLayer(name);
            });
            return(true);
        }
    }

    return(false);
}

bool CMap::RemoveLayer(const std::string& sLayerName)
{
    if(std::this_thread::get_id() != m_ownerThread)
    {
        return false;
    }
    std::unique_lock<std::recursive_mutex> lock(m_layerMutex);
    auto findOne = m_userLayers.find(sLayerName);
    if(m_userLayers.end() == findOne)
    {
        return false;
    }

    const std::string name = findOne->first;
    if(!RemoveLayer(findOne))
    {
        return false;
    }
    lock.unlock();
    m_setObserver.Notify([&name](IMapMessageObserver* observer)
    {
        observer->RemoveLayer(name);
    });
    return true;
}

bool CMap::RemoveLayer(UserLayers::iterator itor)
{
    if(!itor->second->PrepareForRemoval())
    {
        return false;
    }
    // 已挂接的模型由帧入口持有并移除，避免旧地图操作与迁移交错。
    delete itor->second;

    m_userLayers.erase(itor);
    m_layersDirty = true;
    return true;
}
void CMap::GetXYZ(double dLon,double dLat,double dHeight,double& x,double& y ,double&z)
{
    x = y = z = 0;
    const auto state = CurrentMapState();
    if(!state.srs.valid())
    {
        return;
    }
    if(state.Is3D())
    {
        osgEarth::GeoPoint input(IOsgMapSceneNode::s_pWGS84,dLon,dLat,dHeight),converted;
        osg::Vec3d vOut;
        if(!input.transform(state.srs.get(),converted) ||
           !state.srs->transformToWorld(converted.vec3d(),vOut))
        {
            return;
        }
        x = vOut.x();
        y = vOut.y();
        z = vOut.z();
    }
    else
    {
        std::vector<osg::Vec3d> input;
        osg::Vec3d vIn(dLon,dLat,dHeight);
        input.push_back(vIn);
        if(!IOsgMapSceneNode::s_pWGS84->transform(input,state.srs.get()))
        {
            return;
        }
        vIn = input[0];
        x = vIn.x();
        y = vIn.y();
        z = vIn.z();
    }
}
void CMap::GetPOS(double x,double y,double z,double& dLon,double& dLat ,double&dHeight  )
{
    dLon = dLat = dHeight = 0;
    const auto state = CurrentMapState();
    if(!state.srs.valid())
    {
        return;
    }
    if(state.Is3D())
    {
        osg::Vec3d vIn(x,y,z);
        osg::Vec3d vOut;
        if(!state.srs->transformFromWorld(vIn,vOut))
        {
            return;
        }
        osgEarth::GeoPoint input(state.srs.get(),vOut.x(),vOut.y(),vOut.z()),converted;
        if(!input.transform(IOsgMapSceneNode::s_pWGS84.get(),converted))
        {
            return;
        }
        dLon = converted.x();
        dLat = converted.y();
        dHeight = converted.z();
    }
    else
    {
        std::vector<osg::Vec3d> input;
        osg::Vec3d vIn(x,y,z);
        input.push_back(vIn);

        if(!state.srs->transform(input,IOsgMapSceneNode::s_pWGS84.get()))
        {
            return;
        }
        vIn = input[0];
        dLon = vIn.x();
        dLat = vIn.y();
        dHeight = vIn.z();
    }
}
void CMap::getScreenXY(int& x,int& y)
{
    const auto state = CurrentMapState();
    osg::ref_ptr<osgViewer::View> view;
    if(!state.terrain.valid() || !state.srs.valid() || !m_pView.lock(view))
    {
        return;
    }
    osg::Vec3d out_world;

    if(!state.terrain->getWorldCoordsUnderMouse(view.get(),x,y,out_world))
    {
        return;
    }

    osgEarth::GeoPoint eqcPos;

    if(!eqcPos.fromWorld(state.srs.get(),out_world))
    {
        return;
    }
    eqcPos.makeGeographic();

    x = eqcPos.vec3d().x();
    y = eqcPos.vec3d().y();
}
void CMap::ClearLayers()
{
    std::vector<std::string> names;
    {
        std::lock_guard<std::recursive_mutex> lock(m_layerMutex);
        for(const auto& one : m_userLayers)
        {
            names.push_back(one.first);
        }
    }
    for(const auto& name : names)
    {
        RemoveLayer(name);
    }
}

/// 更改地图类型
void CMap::ChangeMapType(MapType mapType)
{
    if(std::this_thread::get_id() != m_ownerThread ||
       (mapType != MAP_2D && mapType != MAP_3D))
    {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(m_stateMutex);
        // 用户地图模式只能通过 LoadUserMap 替换。
        if(!m_acceptRequests || !m_initialized || m_initialType == MAP_USER ||
           (m_state.node.valid() && m_state.type == MAP_USER) ||
           (m_hasCandidate && m_candidate.type == MAP_USER))
        {
            return;
        }
        if(m_state.node.valid() && m_state.type == mapType)
        {
            // 同帧 A→B→A 取消 B，初始地图仍保留首帧挂接。
            m_candidate = m_mapAttached ? OsgMapState{} : m_state;
            m_candidateRoot = m_mapAttached ? nullptr : m_stateRoot.get();
            m_hasCandidate = !m_mapAttached;
            m_notifyCandidate = false;
            return;
        }
    }
    const std::string base = GetDataPath();
    if(!base.empty())
    {
        LoadMap(mapType,base + (mapType == MAP_2D ?
                    "Earth/Projected.earth" : "Earth/Geocentric.earth"),false);
    }
}

/// 返回空间类的指针
ISpaceEnv *CMap::GetSpaceEnv()
{
    return(m_pSpaceEnv);
}

/// 设置地球自转
void CMap::SetEarthSelfRotate(bool bSelfRotate)
{
    std::lock_guard<std::mutex> lock(m_stateMutex);
    if(m_acceptRequests)
    {
        m_requestedSelfRotate = bSelfRotate;
    }
}

void CMap::SetShowAtmosphere(bool bVisible)
{
    std::lock_guard<std::mutex> lock(m_propertyMutex);
    if(m_requestedShowAtmosphere != bVisible || !m_hasAtmosphereRequest)
    {
        m_requestedShowAtmosphere = bVisible;
        m_hasAtmosphereRequest = true;
        m_bAtmosphereChanged = true;
    }
}

/// 设置黑夜颜色
void CMap::SetNightColor(const SceneColor &rColor)
{
    std::lock_guard<std::mutex> lock(m_propertyMutex);
    if(rColor != m_stNightColor)
    {
        m_stNightColor = rColor;
        m_bNightColorChanged = true;
    }
}

void CMap::DateChanged()
{
    // UpdateDate 和默认日期初始化均已持有属性锁，不能重复加锁。
    m_bDateChanged = true;
}

double CMap::getSimulationTime()
{
    std::lock_guard<std::mutex> lock(m_propertyMutex);
    return m_dMJD;
}

void CMap::CaptureFrameProperties()
{
    // 模板帧入口已持有属性锁，时间、颜色和气氛必须取自同一批请求。
    ImplSceneGroup<IMap>::CaptureFrameProperties();
    m_frameMJD = m_dMJD;
    m_frameNightColor = m_stNightColor;
    m_frameShowAtmosphere = m_requestedShowAtmosphere;
    // 二维期间不消费三维属性，后续首次进入三维仍须生效。
    m_frameDateChanged |= std::exchange(m_bDateChanged,false);
    m_frameNightColorChanged |= std::exchange(m_bNightColorChanged,false);
    m_frameAtmosphereChanged |= std::exchange(m_bAtmosphereChanged,false);
}

void CMap::RequestMouseInput(MouseInputType kind,MouseButtonMask button,int x,int y)
{
    // 调用线程只记录像素、请求时地图及订阅身份，不读取相机或拾取场景。
    std::lock_guard<std::mutex> lock(m_stateMutex);
    if(!m_acceptRequests || !m_state.node.valid())
    {
        return;
    }
    MouseInput input;
    input.kind = kind;
    input.button = button;
    input.x = x;
    input.y = y;
    input.map = m_state.node.get();
    input.observers = m_setObserver.Snapshot();
    if(kind == MouseInputType::Move && !m_pendingMouse.empty() &&
       m_pendingMouse.back().kind == MouseInputType::Move &&
       m_pendingMouse.back().map.get() == input.map.get())
    {
        // 仅覆盖相邻移动；保留最新移动自身的订阅批次，不跨越点击。
        m_pendingMouse.back() = std::move(input);
    }
    else
    {
        m_pendingMouse.push_back(std::move(input));
    }
}

/// 鼠标移动消息
void CMap::MouseMove(MouseButtonMask type, int nX, int nY)
{
    RequestMouseInput(MouseInputType::Move,type,nX,nY);
}
void CMap::MouseDown(MouseButtonMask type, int nX, int nY)
{
    RequestMouseInput(MouseInputType::Down,type,nX,nY);
}

void CMap::MouseDblClick(MouseButtonMask  type, int nX, int nY)
{
    RequestMouseInput(MouseInputType::DblClick,type,nX,nY);
}

void CMap::SetLockView(bool bLock)
{
    std::lock_guard<std::mutex> lock(m_stateMutex);
    if(m_acceptRequests)
    {
        m_requestedLockView = bLock;
    }
}

void CMap::SetViewPos(const ScenePos & pos)
{
    auto window = m_pSceneGraph->GetMainWindow();
    auto view = window != nullptr ? window->GetMainViewPoint() : nullptr;
    if(view != nullptr)
    {
        auto viewpoint = view->GetViewPoint();
        viewpoint.stPos = pos;
        view->SetViewPoint(viewpoint,0);
    }
}

double CMap::getEvelation(double dLon, double dLat)
{
    const auto state = CurrentMapState();
    double dHeight = 0;
    if(state.terrain.valid() && state.srs.valid())
    {
        state.terrain->getHeight(state.srs.get(),dLon,dLat,&dHeight);
    }
    return dHeight;
}
/// 初始化场景
void CMap::InitNode()
{
    // 地图由场景长期持有，不能参与普通节点的定时回收。
    SetCanDelete(false);
    ImplSceneGroup<IMap>::InitNode();
    m_pMapRoot = new osg::Group;
    m_pGroup->addChild(m_pMapRoot.get());
    m_pDepth = new osg::Depth;
    m_pGroup->getOrCreateStateSet()->setAttribute(m_pDepth);
    OpenLight(true);

    m_pView=m_pSceneGraph->GetMainWindow()->GetMainViewPoint()->AsOsgViewPoint()->GetOsgView();

    m_bCallOne=false;
    MapType initialType;
    {
        std::lock_guard<std::mutex> lock(m_stateMutex);
        m_initialized = true;
        initialType = m_initialType;
    }
    const std::string base = GetDataPath();
    if(initialType != MAP_USER && !base.empty())
    {
        LoadMap(initialType,base + (initialType == MAP_2D ?
                    "Earth/Projected.earth" : "Earth/Geocentric.earth"),false,true);
    }
    m_pSubscribedWindow = m_pSceneGraph->GetMainWindow();
    m_pSubscribedWindow->SubMessage(this);
    m_pSceneGraph->SceneGraphRender()->SubMessage(this);
}

/// 更新节点
void CMap::UpdateNodeFrame()
{
    // 帧安全点可主动摘取空闲批；记录仅跟踪退役保活，不跟踪其他持有者。
    if(!m_retiredMaps.empty())
    {
        CollectRetiredMaps(GetRetiredMapQueue(),nullptr,nullptr,false);
        m_retiredMaps.erase(std::remove_if(m_retiredMaps.begin(),m_retiredMaps.end(),
            [](const std::weak_ptr<void>& map)
            {
                return map.expired();
            }),m_retiredMaps.end());
    }
    OsgMapState state,previous;
    osg::ref_ptr<osg::Node> previousRoot;
    std::vector<MouseInput> mouseInputs;
    bool changed = false;
    bool notify = false;
    bool selfRotateChanged = false;
    bool modesChanged = false;
    // 与图层操作保持同一锁顺序；状态锁内不调用地图或业务回调。
    std::unique_lock<std::recursive_mutex> layerLock(m_layerMutex);
    {
        std::lock_guard<std::mutex> lock(m_stateMutex);
        if(!m_acceptRequests)
        {
            return;
        }
        selfRotateChanged = m_state.selfRotate != m_requestedSelfRotate;
        modesChanged = selfRotateChanged || m_state.lockView != m_requestedLockView;
        if(m_hasCandidate &&
           (!m_mapAttached || !m_state.node.valid() ||
            m_candidate.node == m_state.node || m_retiredMaps.size() < 4))
        {
            previous = m_mapAttached ? m_state : OsgMapState{};
            previousRoot = m_mapAttached ? m_stateRoot.get() : nullptr;
            m_state = m_candidate;
            m_stateRoot = m_candidateRoot;
            m_candidate = OsgMapState{};
            m_candidateRoot = nullptr;
            m_hasCandidate = false;
            notify = m_notifyCandidate;
            m_notifyCandidate = false;
            m_mapAttached = true;
            changed = true;
        }
        // 候选替换不能覆盖模式请求；本帧取值后到达的请求留给下一帧。
        m_state.selfRotate = m_requestedSelfRotate;
        m_state.lockView = m_requestedLockView;
        state = m_state;
        mouseInputs.swap(m_pendingMouse);
    }
    if(changed)
    {
        // 首次挂接也保留显隐请求，消费时统一校验地图和图层身份。
        if(previous.node.valid())
        {
            if(m_bInstelld)
            {
                m_logDepthBuffer.uninstall(previous.node.get());
                m_bInstelld = false;
            }
            previous.node->getMap()->beginUpdate();
            for(const auto& layer : m_attachedLayers)
            {
                previous.node->getMap()->removeLayer(layer.get());
            }
            previous.node->getMap()->endUpdate();
        }
        m_attachedLayers.clear();
        // 先解除所有旧图父节点，避免二维副本或三维根残留旧图。
        if(m_p3DRoot.valid() && previous.node.valid())
        {
            m_p3DRoot->removeChild(previous.node.get());
        }
        if(m_pNoTran2DMapNode.valid())
        {
            m_pNoTran2DMapNode->removeChildren(0,m_pNoTran2DMapNode->getNumChildren());
        }
        if(m_pLeftTran.valid())
        {
            m_pLeftTran->removeChildren(0,m_pLeftTran->getNumChildren());
        }
        if(m_pRightTran.valid())
        {
            m_pRightTran->removeChildren(0,m_pRightTran->getNumChildren());
        }
        m_pMapRoot->removeChildren(0,m_pMapRoot->getNumChildren());
        /// 如果是三维地球
        if(state.Is3D())
        {
            m_pGroup->getOrCreateStateSet()->setMode(GL_DEPTH_TEST,osg::StateAttribute::ON);
            m_pDepth->setWriteMask(true);

            if(!m_pRotateNode.valid())
            {
                m_pRotateNode = new osg::MatrixTransform;
            }

            if(!m_p3DRoot.valid())
            {
                m_p3DRoot = new osg::Group;
                m_p3DRoot->addChild(m_pAtmosphere->GetNode());
            }
            Init3DLight(state);
            m_p3DRoot->addChild(state.node.get());
            m_pSpaceEnv->SetMainCamara(m_pView->getCamera());
            if(m_pSpaceEnv->GetSpaceBackGround() == nullptr)
            {
                m_pView->getCamera()->setClearMask(GL_DEPTH_BUFFER_BIT|GL_COLOR_BUFFER_BIT);
            }
        }
        else /// 如果是二维地球
        {
            dynamic_cast<IOsgViewPoint*>(m_pSceneGraph->GetMainWindow()->GetMainViewPoint())
                ->GetOsgView()->getCamera()->setClearMask(GL_DEPTH_BUFFER_BIT|GL_COLOR_BUFFER_BIT);
            m_pGroup->getOrCreateStateSet()->setMode(GL_DEPTH_TEST,osg::StateAttribute::OFF);
            m_pDepth->setWriteMask(false);

            if(!m_pNoTran2DMapNode.valid())
            {
                m_pNoTran2DMapNode = new osg::Group;
            }

            m_pNoTran2DMapNode->addChild(state.node.get());

            m_pMapRoot->addChild(m_pNoTran2DMapNode);

            auto dWidth = state.node->getMap()->getProfile()->getExtent().width();
            if(!m_pLeftTran.valid())
            {
                m_pLeftTran = new osg::MatrixTransform;
            }

            m_pLeftTran->addChild(state.node.get());
            m_pLeftTran->setMatrix(osg::Matrix::translate(osg::Vec3d(-dWidth,0.,0.)));

            /// 如果右边的没有
            if(!m_pRightTran.valid())
            {
                m_pRightTran = new osg::MatrixTransform;
            }

            m_pRightTran->addChild(state.node.get());
            m_pRightTran->setMatrix(osg::Matrix::translate(osg::Vec3d(dWidth,0.,0.)));


            /// 添加到根节点
            m_pMapRoot->addChild(m_pRightTran);
            m_pMapRoot->addChild(m_pLeftTran);
        }

    }

    // 切图已清空地图根；仅模式切换时在这里清空，共用唯一的三维挂接入口。
    if(state.Is3D() && (changed || selfRotateChanged))
    {
        if(!changed)
        {
            m_pMapRoot->removeChildren(0,m_pMapRoot->getNumChildren());
        }
        m_pRotateNode->removeChildren(0,m_pRotateNode->getNumChildren());
        if(state.selfRotate)
        {
            m_pRotateNode->addChild(m_p3DRoot);
            m_pMapRoot->addChild(m_pSpaceEnv->AsOsgSceneNode()->GetRealNode());
            m_pMapRoot->addChild(m_pRotateNode);
        }
        else
        {
            m_pRotateNode->addChild(m_pSpaceEnv->AsOsgSceneNode()->GetRealNode());
            m_pMapRoot->addChild(m_pRotateNode);
            m_pMapRoot->addChild(m_p3DRoot);
        }
    }

    if(state.node.valid() && (changed || m_layersDirty))
    {
        // 仅在切图或图层变化后对账；先清标记，保留回调产生的新变化。
        m_layersDirty = false;
        std::vector<osg::ref_ptr<osgEarth::Layer>> desired;
        desired.reserve(m_userLayers.size());
        std::set<osgEarth::Layer*> desiredSet,attachedSet;
        for(const auto& one : m_userLayers)
        {
            desired.push_back(one.second->GetModelLayer());
            desiredSet.insert(one.second->GetModelLayer());
        }
        for(const auto& layer : m_attachedLayers)
        {
            attachedSet.insert(layer.get());
        }
        state.node->getMap()->beginUpdate();
        for(const auto& layer : m_attachedLayers)
        {
            if(desiredSet.count(layer.get()) == 0)
            {
                state.node->getMap()->removeLayer(layer.get());
            }
        }
        std::vector<std::pair<CMapLayer*,std::weak_ptr<void>>> updated;
        for(const auto& one : m_userLayers)
        {
            osg::ref_ptr<osgEarth::Layer> model = one.second->GetModelLayer();
            if(attachedSet.count(model.get()) == 0)
            {
                state.node->getMap()->addLayer(model.get());
                updated.emplace_back(one.second,one.second->GetLifetime());
            }
        }
        state.node->getMap()->endUpdate();
        m_attachedLayers.swap(desired);
        for(const auto& layer : updated)
        {
            // 快照已经发布，图层回调读取的必然是本次生效地图。
            if(!layer.second.expired())
            {
                layer.first->UpdateMapNode();
            }
        }
    }

    // 回调可能删除或重建业务层，遍历存活凭证而不是业务表迭代器。
    std::vector<std::pair<CMapLayer*,std::weak_ptr<void>>> visibleLayers;
    visibleLayers.reserve(m_userLayers.size());
    for(const auto& one : m_userLayers)
    {
        visibleLayers.emplace_back(one.second,one.second->GetLifetime());
    }
    for(const auto& layer : visibleLayers)
    {
        if(!layer.second.expired())
        {
            layer.first->ApplyVisibility();
        }
    }

    // 每帧只消费有限数量。尚未消费的请求仍可被重入回调合并。
    const auto visibilityCount = m_pendingLayerVisibility.size();
    for(std::size_t i = 0;
        i < visibilityCount && !m_pendingLayerVisibility.empty(); ++i)
    {
        const auto request = m_pendingLayerVisibility.front();
        m_pendingLayerVisibility.erase(m_pendingLayerVisibility.begin());
        osg::ref_ptr<osgEarth::MapNode> map;
        osg::ref_ptr<osgEarth::VisibleLayer> layer;
        if(!request.map.lock(map) || !request.layer.lock(layer) ||
           map != state.node || map != CurrentMapState().node)
        {
            continue;
        }
        osgEarth::LayerVector layers;
        map->getMap()->getLayers(layers);
        const auto found = std::find_if(layers.begin(),layers.end(),
            [&layer](const osg::ref_ptr<osgEarth::Layer>& current)
            {
                return current.get() == layer.get();
            });
        if(found != layers.end() && layer->getVisible() != request.visible)
        {
            // 保持原递归锁顺序；先摘请求，回调产生的新请求留待后续消费。
            layer->setVisible(request.visible);
        }
    }
    layerLock.unlock();

    // 图层和父组已解绑后，统一交给模块回收入口；帧内不等待 REX。
    if(previous.node.valid() && previous.node != state.node)
    {
        RetireMap(previous.node.get(),previousRoot.get());
    }

    if(state.Is3D())
    {
        // 实际场景对象只在帧线程修改，属性锁外应用同一批快照。
        if(m_pLight.valid() && (m_frameNightColorChanged || changed))
        {
            m_pLight->setAmbient(osg::Vec4f(
                m_frameNightColor.fR,m_frameNightColor.fG,
                m_frameNightColor.fB,m_frameNightColor.fA));
            m_frameNightColorChanged = false;
        }
        if(m_pAtmosphere != nullptr && m_frameAtmosphereChanged)
        {
            m_pAtmosphere->SetVisible(m_frameShowAtmosphere);
            m_frameAtmosphereChanged = false;
        }
        /// 星空背景更新
        if(nullptr != m_pSpaceEnv)
        {
            if(m_frameDateChanged || changed || selfRotateChanged)
            {
                Math::CMatrix RoateMatrix;
                Math::CMatrix EmptyMatrix;
                if(state.selfRotate)
                {
                    RoateMatrix = Aerospace::CCoorSys::J20002ECF(m_frameMJD);
                    m_pSpaceEnv->UpdateDate(m_frameMJD,EmptyMatrix,RoateMatrix);
                }
                else
                {
                    RoateMatrix = Aerospace::CCoorSys::ECF2J2000(m_frameMJD);
                    m_pSpaceEnv->UpdateDate(m_frameMJD,RoateMatrix,EmptyMatrix);
                }

                if(RoateMatrix)
                {
                    m_pRotateNode->setMatrix(osg::Matrix(RoateMatrix(0,0),RoateMatrix(0,1),RoateMatrix(0,2),0.,
                                                         RoateMatrix(1,0),RoateMatrix(1,1),RoateMatrix(1,2),0.,
                                                         RoateMatrix(2,0),RoateMatrix(2,1),RoateMatrix(2,2),0.,
                                                         0.,0.,0.,1.));
                }
                m_frameDateChanged = false;
            }

            const Math::CVector& vSunPos = m_pSpaceEnv->GetSunPos();
            if(vSunPos)
            {
                osg::Vec3 npos(vSunPos.GetX(),vSunPos.GetY(),vSunPos.GetZ());
                m_pLight->setPosition(osg::Vec4(npos,.0));
                m_pLightPosUniform->set(npos/npos.length());
            }
        }
    }

    // 图层、地图挂接和空间环境更新完成后，在所有业务锁外统一同步视口。
    if(changed || modesChanged)
    {
        m_pSceneGraph->SceneGraphRender()->SyncMapViews(state);
    }

    // 地图与相机已同步，每条输入用自己的原始像素拾取；换图后丢弃旧图输入。
    for(const auto& input : mouseInputs)
    {
        osg::ref_ptr<osgEarth::MapNode> map;
        if(!input.map.lock(map) || map != state.node)
        {
            continue;
        }
        int x = input.x;
        int y = input.y;
        ScenePos position;
        if(!ConvertCoord(x,y,position,0))
        {
            continue;
        }
        const auto kind = input.kind;
        const auto button = input.button;
        // 锁外向原订阅批次派发不可变结果，回调不捕获地图对象。
        input.observers.Notify([kind,button,position](IMapMessageObserver* observer)
        {
            if(kind == MouseInputType::Move)
            {
                observer->MousePos(position.dX,position.dY,position.dZ);
            }
            else if(kind == MouseInputType::Down)
            {
                observer->MouseDown(button,position.dX,position.dY,position.dZ);
            }
            else
            {
                observer->MouseDblClick(button,position.dX,position.dY,position.dZ);
            }
        });
    }

    if(state.Is3D())
    {
        /// 防止三维穿地
        //if(0)
        {
            auto pEarthManipulator = dynamic_cast<osgEarth::EarthManipulator*>(m_pView->getCameraManipulator());

            /// 获取操作器的距离
            if(nullptr != pEarthManipulator)
            {
                if(pEarthManipulator->getViewpoint().range().value() < 22000)
                {
                    if(!m_bInstelld)
                    {
                        m_logDepthBuffer.install(state.node.get());
                        m_bInstelld=true;
                    }
                }
                else
                {
                    if(m_bInstelld)
                    {
                        m_logDepthBuffer.uninstall(state.node.get());
                        m_bInstelld=false;
                    }
                }
            }
        }
    }

    if(changed && notify)
    {
        m_setObserver.Notify([&state](IMapMessageObserver* observer)
        {
            observer->MapTypeChanged(state.type);
        });
    }
}

/// 加载地图数据
bool CMap::LoadMap(MapType type,const std::string& path,bool refresh,bool initial)
{
    if(path.empty() || std::this_thread::get_id() != m_ownerThread)
    {
        return false;
    }
    {
        std::lock_guard<std::mutex> lock(m_stateMutex);
        if(!m_acceptRequests || !m_initialized)
        {
            return false;
        }
    }
    // 失败路径下次强制重读，避免资源缓存阻止同路径修复后重试。
    const bool reload = refresh || m_rejectedPaths.count(path) != 0;
    auto root = m_pSceneGraph->ResouceLoader()->LoadNode(path,false,reload);
    OsgMapState candidate;
    candidate.type = type;
    candidate.node = root.valid() ? osgEarth::MapNode::findMapNode(root.get()) : nullptr;
    bool prepared = false;
    if(candidate.node.valid())
    {
        std::lock_guard<std::mutex> lock(m_stateMutex);
        // 已生效或待提交的节点已经准备完成，不能再次 open 或改写 GL 状态。
        const OsgMapState* existing = nullptr;
        if(candidate.node == m_state.node)
        {
            existing = &m_state;
        }
        else if(m_hasCandidate && candidate.node == m_candidate.node)
        {
            existing = &m_candidate;
        }
        if(existing != nullptr)
        {
            candidate.srs = existing->srs;
            candidate.terrain = existing->terrain;
            prepared = true;
        }
    }
    bool valid = candidate.node.valid();
#if OSGEARTH_VERSION_GREATER_OR_EQUAL(3,0,0)
    if(valid && !prepared)
    {
        valid = candidate.node->open();
    }
#endif
    if(valid)
    {
        valid = candidate.node->getMap() != nullptr &&
                candidate.node->getMap()->getProfile() != nullptr;
        if(!prepared)
        {
            candidate.srs = candidate.node->getMapSRS();
            candidate.terrain = candidate.node->getTerrain();
        }
        valid = valid && candidate.srs.valid() && candidate.terrain.valid() &&
                (type == MAP_USER || candidate.Is3D() == (type == MAP_3D));
    }
    if(!valid)
    {
        if(root.valid())
        {
            m_rejectedPaths.insert(path);
        }
        else
        {
            m_rejectedPaths.erase(path);
        }
        return false;
    }
    m_rejectedPaths.erase(path);
    if(!prepared)
    {
        osgEarth::GLUtils::setGlobalDefaults(candidate.node->getOrCreateStateSet());
    }
    // 这些对象会调用业务工厂，必须在所属线程准备，不能推迟到渲染帧。
    if(candidate.Is3D())
    {
        if(m_pAtmosphere == nullptr)
        {
            auto atmosphere = new CAtmosphere(m_pSceneGraph);
            if(atmosphere->GetNode() == nullptr)
            {
                // 不缓存空壳，不创建太空环境，也不发布或通知候选地图。
                delete atmosphere;
                osg::notify(osg::WARN)
                        << "三维地图缺少有效 IEllipsoidSensor，保留原地图: "
                        << path << std::endl;
                return false;
            }
            atmosphere->m_pEllipsoid->AsOsgSceneNode()->SetCanDelete(false);
            m_pAtmosphere = atmosphere;
        }
        if(m_pSpaceEnv == nullptr)
        {
            m_pSpaceEnv = new CSpaceEnv(m_pSceneGraph);
            m_pSpaceEnv->Init();
            time_t timep;
            time(&timep);
            auto p = gmtime(&timep);
            if(p != nullptr)
            {
                Aerospace::CDate data(p->tm_year+1900,p->tm_mon+1,
                    p->tm_mday,p->tm_hour,p->tm_min,p->tm_sec,UTC);
                std::lock_guard<std::mutex> lock(m_propertyMutex);
                // 首次三维加载不能覆盖用户此前显式指定的日期。
                if(!m_hasExplicitDate)
                {
                    m_dMJD = data.GetMJD();
                    DateChanged();
                }
            }
        }
    }
    {
        std::lock_guard<std::mutex> lock(m_stateMutex);
        if(!m_acceptRequests)
        {
            return false;
        }
        candidate.selfRotate = m_state.selfRotate;
        candidate.lockView = m_state.lockView;
        if(initial)
        {
            // 默认地图初始化完成即可查询；图形挂接仍由首帧完成。
            m_state = candidate;
            m_stateRoot = root;
        }
        if(!initial && m_state.node == candidate.node && m_state.type == candidate.type)
        {
            m_candidate = m_mapAttached ? OsgMapState{} : m_state;
            m_candidateRoot = m_mapAttached ? nullptr : m_stateRoot.get();
            m_hasCandidate = !m_mapAttached;
            m_notifyCandidate = false;
            return true;
        }
        m_candidate = candidate;
        m_candidateRoot = root;
        m_hasCandidate = true;
        m_notifyCandidate = !initial;
    }
    return true;
}

/// 初始化光线
void CMap::Init3DLight(const OsgMapState& state)
{
    SetFrameState(PHONGLIGHTING_STATE,true);
    osg::Vec3f lightPos(0.0f, 0.0f, 1.0f);
    if(!m_pLight.valid())
    {
        m_p3DRoot->setStateSet(m_pSceneGraph->ResouceLoader()->GetOrCreateStateSet(m_unStateSet));
        osg::LightSource* lightSource = new osg::LightSource();
        m_pLight = new osgEarth::LightGL3(0);
        m_pLight->setPosition(osg::Vec4f(0.0f,0.0f,1.0f,0.0f));
        m_pLight->setAmbient(osg::Vec4f(m_frameNightColor.fR,m_frameNightColor.fG,
                                      m_frameNightColor.fB,m_frameNightColor.fA));
        m_pLight->setDiffuse(osg::Vec4f(1.0f,1.0f,1.0f,1.0f));
        m_pLight->setSpecular(osg::Vec4f(1.0f,1.0f,1.0f,1.0f));
        lightSource->setLight(m_pLight);
        lightSource->setCullingActive(false);
        m_p3DRoot->addChild(lightSource);
        lightSource->addCullCallback(new osgEarth::LightSourceGL3UniformGenerator);
    }
    osg::StateSet* stateset = m_pGroup->getOrCreateStateSet();
    m_pLightPosUniform = stateset->getOrCreateUniform("atmos_v3LightDir",osg::Uniform::FLOAT_VEC3);
    m_pLightPosUniform->set( lightPos / lightPos.length());

    const osgEarth::Ellipsoid& rEllipsoid = state.srs->getEllipsoid();
    float fInnerRadius = osg::minimum(rEllipsoid.getRadiusEquator(),rEllipsoid.getRadiusPolar());
    float fOuterRadius = fInnerRadius * 1.025;

    stateset->getOrCreateUniform("atmos_fInnerRadius", osg::Uniform::FLOAT)->set(fInnerRadius);
    stateset->getOrCreateUniform("atmos_fOuterRadius", osg::Uniform::FLOAT)->set(fOuterRadius);

    stateset = m_p3DRoot->getOrCreateStateSet();
    stateset->setDefine("OE_NUM_LIGHTS", "1");
    if(m_frameOpenLight)
    {
        osgEarth::GLUtils::setLighting(state.node->getOrCreateStateSet(),osg::StateAttribute::ON);
    }

    m_p3DRoot->setStateSet(stateset);


    const Math::CVector& vSunPos = m_pSpaceEnv->GetSunPos();
    if(vSunPos)
    {
        osg::Vec3 npos(vSunPos.GetX(),vSunPos.GetY(),vSunPos.GetZ());
        m_pLight->setPosition(osg::Vec4(npos,.0));
        m_pLightPosUniform->set(npos/npos.length());
    }
}

static const char s_sMap2D[]="IMap2D";
static const char s_sMap3D[]="IMap3D";
static const char s_sMapUser[]="IMapUser";
ISceneNode* CreateNode(ISceneGraph*pSceneGraph,const std::string& sInterfaceName)
{
    if(sInterfaceName == s_sMap2D)
    {
        auto pMap = new CMap(pSceneGraph);
        pMap->SetType(MAP_2D);
        return(pMap);
    }
    else if(sInterfaceName == s_sMap3D)
    {
        auto pMap = new CMap(pSceneGraph);
        pMap->SetType(MAP_3D);
        return(pMap);
    }
    else if(sInterfaceName == s_sMapUser)
    {
        auto pMap = new CMap(pSceneGraph);
        pMap->SetType(MAP_USER);
        return(pMap);
    }
    else
    {
        return(nullptr);
    }
}

bool QueryInterface(std::string& sInterfaceName)
{
    sInterfaceName = s_sMap2D;
    sInterfaceName += " ";
    sInterfaceName += s_sMap3D;
    sInterfaceName += " ";
    sInterfaceName += s_sMapUser;
    return(true);
}

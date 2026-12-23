#include <VersionMathCommon.h>
#include <Math/Intpol.h>
#include <Math/VecMat.h>
#include <Plot/SceneShape/ISensor.h>
#include <Plot/SceneShape/ILine.h>
#include <Plot/Common/ISceneAttitudeGroup.h>
#include <Plot/Common/ISceneScaleGroup.h>
#include <Plot/Common/ISceneLodGroup.h>
#include <Plot/SceneShape/IImage.h>
#include <Plot/IPlot.h>
#include <Plot/NodeCreate.h>
#include <Plot/Common/ISceneModel.h>
#include <Plot/Map/IMap.h>
#include <Plot/Map/SpaceEnv/ISpaceEnv.h>
#include <Inner/OsgExtern/IOsgMapSceneNode.h>
#include <sstream>
#include <algorithm>
#include <cmath>
#include <osg/Vec3d>
#include "SatelliteShow.h"
#include "GisMath/GisMath.h"

static char S_3DSatllite[]="ISatellite";

namespace
{
// Only the display polyline is resampled. Ephemerides and 2D ECF tracks remain unchanged.
std::vector<ScenePos> BuildOrbitLine(const std::vector<double>& times,
    const std::vector<Math::CVector>& samples,size_t first,size_t last)
{
    std::vector<ScenePos> points;
    points.reserve(last-first);
    size_t remainingInsertions=65536;
    for(size_t i=first;i<last;++i)
    {
        const auto& sample=samples[i];
        if(sample.Size() < 3) return {};
        const osg::Vec3d p1(sample(0),sample(1),sample(2));
        if(!std::isfinite(p1.x()) || !std::isfinite(p1.y()) || !std::isfinite(p1.z())) return {};
        if(i == first || remainingInsertions == 0 || sample.Size() < 6 || samples[i-1].Size() < 6)
        {
            points.push_back(ScenePos{p1.x(),p1.y(),p1.z()});
            continue;
        }
        const auto& previous=samples[i-1];
        const osg::Vec3d p0(previous(0),previous(1),previous(2));
        const osg::Vec3d chord=p1-p0;
        // MJD differences are days; velocities are metres/second.
        const double seconds=(times[i]-times[i-1])*86400.0;
        const osg::Vec3d m0=osg::Vec3d(previous(3),previous(4),previous(5))*seconds;
        const osg::Vec3d m1=osg::Vec3d(sample(3),sample(4),sample(5))*seconds;
        const double distance=chord.length(),travel0=m0.length(),travel1=m1.length();
        // Degenerate timestamps/velocities, repeated positions and undersampled whole turns
        // cannot establish an arc: retain their original segment rather than inventing loops.
        if(!std::isfinite(seconds) || seconds <= 0 || !std::isfinite(distance) || distance <= 1.0e-6 ||
           !std::isfinite(travel0) || !std::isfinite(travel1) || travel0 <= 0 || travel1 <= 0 ||
           travel0 > distance*4 || travel1 > distance*4 || m0*chord < 0 || m1*chord < 0)
        {
            points.push_back(ScenePos{p1.x(),p1.y(),p1.z()});
            continue;
        }
        const osg::Vec3d a=(p0-p1)*2+m0+m1,b=(p1-p0)*3-m0*2-m1;
        // A cubic's second derivative is linear. Its endpoint maximum bounds each
        // subsegment's chord error by M/(8*n*n), without a recursive allocation tree.
        const double secondDerivative=std::max((b*2).length(),(a*6+b*2).length());
        const double tolerance=std::max(1.0,std::min(250.0,distance*1.0e-4));
        const size_t limit=std::min<size_t>(64,remainingInsertions+1);
        const size_t subdivisions=std::isfinite(secondDerivative) ?
            static_cast<size_t>(std::clamp(std::ceil(std::sqrt(secondDerivative/(8*tolerance))),
                                          1.0,static_cast<double>(limit))) : 1;
        for(size_t step=1;step<subdivisions;++step)
        {
            const double t=static_cast<double>(step)/subdivisions;
            const auto point=((a*t+b)*t+m0)*t+p0;
            points.push_back(ScenePos{point.x(),point.y(),point.z()});
        }
        remainingInsertions-=subdivisions-1;
        // Keep the supplied endpoint exactly, including the last sample of the full day.
        points.push_back(ScenePos{p1.x(),p1.y(),p1.z()});
    }
    return points;
}
}

bool CSatelliteShow::PrepareDependencies()
{
    auto plot = m_pSceneGraph != nullptr ? m_pSceneGraph->GetPlot() : nullptr;
    m_pOribit = PlotCreate::Node<ILine>(plot, "ILine");
    m_pImage = PlotCreate::Node<IImage>(plot, "IImage");
    m_pImage3D = PlotCreate::Node<IImage>(plot, "IImage");
    m_pSatelliteName = PlotCreate::Node<ILabel>(plot, "ILabel");
    m_pSatelliteName2D = PlotCreate::Node<ILabel>(plot, "ILabel");
    m_pSatellitShow2D = PlotCreate::Node<IMapLocation>(plot, "IMapLocation");
    const auto validateDependencies = [](const auto& dependencies)
    {
        for(auto node : dependencies)
        {
            if(node == nullptr || node->AsOsgSceneNode() == nullptr ||
               node->AsOsgSceneNode()->GetRealNode() == nullptr)
            {
                return false;
            }
        }
        return true;
    };
    ISceneNode* dependencies[] = {
        m_pOribit, m_pImage, m_pImage3D,
        m_pSatelliteName, m_pSatelliteName2D, m_pSatellitShow2D
    };
    if (!validateDependencies(dependencies))
        return false;

    // 两套表现只在所属线程创建，帧回调仅切换显隐。
    m_pSatellite = PlotCreate::Group<ISceneAttitudeGroup>(plot, ATTITUDE_GROUP);
    m_pSatelliteAtt = PlotCreate::Group<ISceneAttitudeGroup>(plot, ATTITUDE_GROUP);
    m_pSatelliteAtt2D = PlotCreate::Group<ISceneAttitudeGroup>(plot, ATTITUDE_GROUP);
    m_pSatelliteScale = PlotCreate::Group<ISceneScaleGroup>(plot, SCALE_GROUP);
    auto pAutoImage2D = PlotCreate::Group<ISceneScaleGroup>(plot, SCALE_GROUP);
    auto pAutoImage3D = PlotCreate::Group<ISceneScaleGroup>(plot, SCALE_GROUP);
    auto pAttPic = PlotCreate::Group<ISceneAttitudeGroup>(plot, ATTITUDE_GROUP);
    m_pSatelliteLod = PlotCreate::Group<ISceneLodGroup>(plot, LOD_GROUP);
    ISceneNode* groups[] = {
        m_pSatellite, m_pSatelliteAtt, m_pSatelliteAtt2D, m_pSatelliteScale,
        pAutoImage2D, pAutoImage3D, pAttPic, m_pSatelliteLod
    };
    if (!validateDependencies(groups))
        return false;

    pAutoImage2D->SetAutoScal(true);
    pAutoImage2D->SetMinScal(1.);
    pAutoImage3D->SetAutoScal(true);
    pAutoImage3D->SetMinScal(1.);
    SceneAttitude attPic;
    attPic.dYaw = 180;
    pAttPic->SetAttitude(attPic);
    if (!m_pSatellite->AddSceneNode(m_pSatelliteAtt) ||
        !pAutoImage2D->AddSceneNode(m_pImage) ||
        !m_pSatelliteAtt2D->AddSceneNode(pAutoImage2D) ||
        !pAutoImage3D->AddSceneNode(m_pImage3D) ||
        !pAttPic->AddSceneNode(pAutoImage3D) ||
        !m_pSatelliteLod->AddSceneNode(pAttPic) ||
        !m_pSatelliteLod->AddSceneNode(m_pSatelliteScale) ||
        !m_pSatelliteAtt->AddSceneNode(m_pSatelliteLod))
    {
        return false;
    }

    m_locationLifetime = m_pSatellitShow2D->AsOsgSceneNode()->GetLifetime();
    m_pSatellitShow2D->SetSceneNode(m_pSatelliteAtt2D);
    m_pSatellitShow2D->SetVisible(false);
    if (m_pSatellitShow2D->SceneNode() != m_pSatelliteAtt2D)
        return false;

    // 每颗卫星独占图层，清理和显隐不影响其他卫星。
    std::ostringstream layerName;
    layerName << "SatelliteShow/" << this;
    m_sLayerName = layerName.str();
    auto pMap = m_pSceneGraph->GetMap();
    if (pMap != nullptr)
    {
        for (const auto& name : pMap->GetMapLayers())
        {
            if (name == m_sLayerName)
                return false;
        }
        m_pLayer = pMap->CreateLayer(m_sLayerName);
        if (m_pLayer == nullptr)
            return false;
        if (m_pSceneGraph->GetMap() != pMap ||
            m_pLayer->AddSceneNode(m_pSatellitShow2D) == 0)
        {
            pMap->RemoveLayer(m_pLayer);
            m_pLayer = nullptr;
            m_layerLifetime.reset();
            return false;
        }
        m_layerLifetime = m_pLayer->GetLifetime();
    }
    return true;
}

void CSatelliteShow::InitNode()
{
    m_stNowPos.Resize(6);
    m_satelliteWgs84PV.Resize(6);
    ImplSceneGroup<ISatellite>::InitNode();

	m_pSatelliteScale->SetAutoScal(false);
	m_pSatelliteScale->SetMinScal(1);
    AddSceneNode(m_pSatellite);

    m_pOribit->SetLineWidth(m_oribitWidth);
    AddSceneNode(m_pOribit);

    m_pImage->AlwasOnTop(true);
    m_pSatelliteLod->SetLevelsInfo(std::vector<float>(1, static_cast<float>(m_lodDis)));

    m_pSatelliteName->SetFontSize(15);
    m_pSatelliteName->SetFont("fonts/msyh.ttf");
    m_pSatelliteName->SetAttachNode(m_pSatelliteAtt);
    m_pSatelliteName2D->SetFontSize(15);
    m_pSatelliteName2D->SetFont("fonts/msyh.ttf");
    m_pSatelliteName2D->AlwasOnTop(true);
    m_pSatelliteName2D->SetAttachNode(m_pSatelliteAtt2D);

    NameChanged();
    SetPicPath(m_sPicPath);
    ModelChanged();
    m_bCallOne = false;
    NodeChanged();
}

void CSatelliteShow::UpdateNodeFrame()
{
    // 先读取地图快照，再取显示锁；持锁期间不调用 CMap。
    const auto state = ReadMapState(m_pSceneGraph->GetMap());
    const int dimension = !state.node.valid() ? 0 : (state.Is3D() ? 3 : 2);
    std::lock_guard<std::mutex> lock(m_displayMutex);
    if (m_displayRetired)
        return;
    if (m_displayVisible != m_frameVisible)
    {
        m_displayVisible = m_frameVisible;
        m_displayDirty = true;
    }
    if (!m_displayDirty && m_appliedDimension == dimension)
        return;

    const bool show3D = dimension == 3 && m_displayVisible;
    const bool show2D = dimension == 2 && m_displayVisible;
    // 子节点的请求在其下一次队列分发应用；本节点掩码仍在当前帧应用。
    // 附着对象的显隐通知由 SetVisible 在属性锁外同步传播。
    if (IsChildAlive(m_pSatellite))
        m_pSatellite->SetVisible(show3D);
    if (IsChildAlive(m_pOribit))
        m_pOribit->SetVisible(show3D);
    if (!m_locationLifetime.expired())
        m_pSatellitShow2D->SetVisible(show2D && m_hasEcfPosition);
    for (auto pLine : m_pOribit2DList)
    {
        auto lifetime = m_oribit2DLifetimes.find(pLine);
        if (lifetime != m_oribit2DLifetimes.end() && !lifetime->second.expired())
            pLine->SetVisible(show2D);
    }
    m_appliedDimension = dimension;
    m_displayDirty = false;
}

void CSatelliteShow::PrepareForRemoval()
{
    BeginRemoval();
    IMapLayer* pLayer{};
    {
        std::lock_guard<std::mutex> lock(m_displayMutex);
        if (m_displayRetired)
            return;
        m_displayRetired = true;
        if (!m_layerLifetime.expired())
            pLayer = m_pLayer;
        m_pLayer = nullptr;
        m_layerLifetime.reset();
        m_pSatellitShow2D = nullptr;
        m_locationLifetime.reset();
        m_pOribit2DList.clear();
        m_oribit2DLifetimes.clear();
    }

    // 释放显示锁后退役图层，避免地图退役与帧回调互相等待。
    auto pMap = m_pSceneGraph->GetMap();
    if (pMap != nullptr && pLayer != nullptr)
        pMap->RemoveLayer(pLayer);
    ImplSceneGroup<ISatellite>::PrepareForRemoval();
}


/// 设置卫星轨道
void CSatelliteShow::SetJ2000Oribit(const std::vector<double> &vTime, const std::vector<Math::CVector> &rOribitInfo)
{
    {
        std::lock_guard<std::mutex> lock(m_displayMutex);
        m_hasEcfPosition = false;
        m_displayDirty = true;
    }
    // 更换已有轨道后，旧地固数据不能作为新轨道的位置证明。
    if (!m_vdMjd.empty())
    {
        m_vEcfOribit.clear();
        Cal2DOribit(m_vEcfOribit);
    }
    m_vOribit = rOribitInfo;
    m_vdMjd = vTime;
    if (vTime.size() < 2 || vTime.size() != rOribitInfo.size())
    {
        m_dStep = 0.;
        m_pOribit->SetMultPos(std::vector<ScenePos>());
        return;
    }
    m_dStart = vTime[0];
    m_dEnd = vTime[vTime.size()-1];
    m_dStep = vTime[1]-vTime[0];

    m_pOribit->SetMultPos(BuildOrbitLine(vTime,rOribitInfo,0,rOribitInfo.size()));
    NowTimeChanged();
}

void CSatelliteShow::SetECFOribit(const std::vector<Math::CVector>& vOribitInfo)
{
    {
        std::lock_guard<std::mutex> lock(m_displayMutex);
        m_hasEcfPosition = false;
        m_displayDirty = true;
    }
    m_vEcfOribit = vOribitInfo;
    Cal2DOribit(vOribitInfo);
    // 即使仿真时间未改变，也要刷新替换后的地固位置。
    NowTimeChanged();
}

/// 增加传感器
void CSatelliteShow::AddSensor(int id, ISensor *pSensor)
{
    if(pSensor == nullptr || pSensor->GetBoundSceneGraph() != m_pSceneGraph ||
       m_vSensor.find(pSensor) != m_vSensor.end() ||
       !IsChildAlive(m_pSatellite))
    {
        return;
    }

    auto sensorNode = pSensor->AsOsgSceneNode();
    if (sensorNode == nullptr || sensorNode->GetRealNode() == nullptr)
        return;
    auto pAtt = PlotCreate::Group<ISceneAttitudeGroup>(
        m_pSceneGraph->GetPlot(), ATTITUDE_GROUP);
    if (pAtt == nullptr || pAtt->AsOsgSceneNode() == nullptr ||
        pAtt->AsOsgSceneNode()->GetRealNode() == nullptr)
        return;
    if (!pAtt->AddSceneNode(pSensor))
        return;
    if (!m_pSatellite->AddSceneNode(pAtt))
    {
        pAtt->RemoveSceneNode(pSensor);
        return;
    }

    m_vSensor.insert(pSensor);
    m_SensorAttMap[id] = pAtt;
}

const Math::CVector& CSatelliteShow::GetSatelliteWgs84PV() const
{
    return m_satelliteWgs84PV;
}

void CSatelliteShow::SetScale(double dScale)
{
    m_pSatelliteScale->SetScal(dScale);
}

void CSatelliteShow::SetCorrectAttitude(const SceneAttitude& rAttitude)
{
    m_satelliteCorrectAttitude = rAttitude;
    if(nullptr != m_pModel)
    {
        m_pModel->InitAttitude(m_satelliteCorrectAttitude);
    }
}

void CSatelliteShow::SetAttitude(const SceneAttitude& rAttitude)
{
    m_satelliteAttitude = rAttitude;
    m_pSatelliteAtt->SetAttitude(rAttitude);
    m_pSatelliteAtt2D->SetAttitude(rAttitude);
}

const SceneAttitude &CSatelliteShow::GetAttitude() const
{
    return(m_satelliteAttitude);
}

void CSatelliteShow::SetSensorAttitude(int id, const SceneAttitude& rAttitude)
{
    if (m_SensorAttMap.find(id) != m_SensorAttMap.end())
    {
        m_SensorAttMap[id]->SetAttitude(rAttitude);
        m_SensorAttValueMap[id] = rAttitude;
    }
}

const SceneAttitude &CSatelliteShow::GetSensorAttitude(int id) const
{
    auto pFindOne = m_SensorAttValueMap.find(id);
    if (pFindOne != m_SensorAttValueMap.end())
    {
        return(pFindOne->second);
    }
    else
    {
        static SceneAttitude s_Attitude;
        return(s_Attitude);
    }
}

void CSatelliteShow::UpdateJ2000OribitShow(double beginTime, double duration)
{
    if(duration == 0)
    {
        m_pOribit->SetMultPos(std::vector<ScenePos>());
        if(m_vdMjd.size() > 2)
            Cal2DOribit(std::vector<Math::CVector>());
        return;
    }
    if (m_vdMjd.size() >= 2 && m_vdMjd.size() == m_vOribit.size())
    {
        double dStep = m_vdMjd[1] - m_vdMjd[0];
        double dTimeCount = 0;

        size_t first=m_vOribit.size(),last=first;
        std::vector<Math::CVector> v2DOribitInfo;
        int index = 0;
        for (auto iter = m_vOribit.begin();iter != m_vOribit.end();++iter)
        {
            if (dTimeCount * 86400 >= beginTime)
            {
                first=std::min(first,static_cast<size_t>(index));
                last=static_cast<size_t>(index)+1;
                if (static_cast<size_t>(index) < m_vEcfOribit.size())
                    v2DOribitInfo.push_back(m_vEcfOribit[index]);
            }
            if (dTimeCount * 86400 > (duration + beginTime))
                break;
            dTimeCount += dStep;
            index++;
        }
        m_pOribit->SetMultPos(BuildOrbitLine(m_vdMjd,m_vOribit,first,last));
        if(m_vdMjd.size() > 2)
            Cal2DOribit(v2DOribitInfo);
    }
}

void CSatelliteShow::SetFont(int fontSize, SceneColor fontFillColor, SceneColor fontOutColor)
{
    m_pSatelliteName->SetFontSize(fontSize);
    m_pSatelliteName2D->SetFontSize(fontSize);
}

void CSatelliteShow::SetPicPath(const std::string& sPicPath)
{
    m_sPicPath = sPicPath;
    if (m_pImage != nullptr)
        m_pImage->SetImagePath(sPicPath);
    if (m_pImage3D != nullptr)
        m_pImage3D->SetImagePath(sPicPath);
}

void CSatelliteShow::SetLodDis(double dis)
{
    m_lodDis = dis;
    if (m_pSatelliteLod != nullptr)
        m_pSatelliteLod->SetLevelsInfo(std::vector<float>(1, static_cast<float>(dis)));
}

void CSatelliteShow::Clear2DNodes()
{
    // 判活和图层结构操作必须在同一所属线程完成。
    if (std::this_thread::get_id() != m_layerOwnerThread)
        return;
    std::lock_guard<std::mutex> lock(m_displayMutex);
    if (m_displayRetired)
        return;
    if (m_layerLifetime.expired())
    {
        m_pLayer = nullptr;
        m_layerLifetime.reset();
    }
    if (m_pLayer != nullptr)
    {
        if (!m_locationLifetime.expired())
            m_pLayer->RemoveSceneNode(m_pSatellitShow2D);
        for (auto c : m_pOribit2DList)
        {
            auto lifetime = m_oribit2DLifetimes.find(c);
            if (lifetime != m_oribit2DLifetimes.end() && !lifetime->second.expired())
                m_pLayer->RemoveSceneNode(c);
        }
    }
    m_pSatellitShow2D = nullptr;
    m_locationLifetime.reset();
    m_pOribit2DList.clear();
    m_oribit2DLifetimes.clear();
    m_hasEcfPosition = false;
    m_displayDirty = true;
}

void CSatelliteShow::SetOribitWidth(int width)
{
    m_oribitWidth = width;
    m_pOribit->SetLineWidth(width);
    std::lock_guard<std::mutex> lock(m_displayMutex);
    for (auto c : m_pOribit2DList)
    {
        auto lifetime = m_oribit2DLifetimes.find(c);
        if (lifetime != m_oribit2DLifetimes.end() && !lifetime->second.expired())
        {
            auto line = c->GetDrawLine();
            line->SetLineWidth(width);
        }
    }
}

/// 模型修改
void CSatelliteShow::ModelChanged()
{
    if(nullptr != m_pModel)
    {
        m_pSatelliteScale->RemoveSceneNode(m_pModel);
        m_pModel = nullptr;
    }

    if (!m_sModelPath.empty())
    {
        auto pNode = m_pSceneGraph->GetPlot()->LoadSceneNode(m_sModelPath);
        if (pNode != nullptr && pNode->AsOsgSceneNode() != nullptr &&
            pNode->AsOsgSceneNode()->GetRealNode() != nullptr)
            m_pModel = pNode->AsSceneModel();
    }

    if (m_pModel != nullptr)
    {
        m_pModel->InitAttitude(m_satelliteCorrectAttitude);
        if (!m_pSatelliteScale->AddSceneNode(m_pModel))
            m_pModel = nullptr;
    }
    // 模型加载失败时，近距离仍保留卫星图标。
    m_pSatelliteLod->SetLevelsInfo(std::vector<float>(
        1, m_pModel != nullptr ? static_cast<float>(m_lodDis) : 0.f));
}

///名称修改
void CSatelliteShow::NameChanged()
{
    if(nullptr != m_pSatelliteName)
    {
        m_pSatelliteName->SetText(m_sName);
    }
    if (m_pSatelliteName2D != nullptr)
        m_pSatelliteName2D->SetText(m_sName);
}

///更新位置
void CSatelliteShow::NowTimeChanged()
{
    double dTime[3];

    if(m_vdMjd.size() < 3 || m_vOribit.size() != m_vdMjd.size() ||
       fabs(m_dStep)<1e-9 || m_dNowMJD < m_dStart || m_dNowMJD > m_dEnd)
    {
        std::lock_guard<std::mutex> lock(m_displayMutex);
        if (m_hasEcfPosition)
        {
            m_hasEcfPosition = false;
            m_displayDirty = true;
        }
        return;
    }

    /// 时间跨度
    double dSpend = m_dNowMJD - m_dStart;

    /// 定位数据位置

    int nIndex = dSpend/m_dStep;

    /// 过滤掉非法值
    if(1 > nIndex)
    {
        nIndex = 1;
    }
    else if(nIndex > m_vdMjd.size() -2)
    {
        nIndex = m_vdMjd.size() - 2;
    }

    m_nIndex = nIndex;

    /// 赋值
    dTime[0] = m_vdMjd[m_nIndex-1];
    dTime[1] = m_vdMjd[m_nIndex];
    dTime[2] = m_vdMjd[m_nIndex+1];

    /// 计算插值
    //当前wgs84位置
    const bool hasEcfPosition = m_vEcfOribit.size() >= m_vdMjd.size();
    if (hasEcfPosition)
    {
        m_satelliteWgs84PV(0) = CalItNewtonEcf(dTime, m_dNowMJD, 0);
        m_satelliteWgs84PV(1) = CalItNewtonEcf(dTime, m_dNowMJD, 1);
        m_satelliteWgs84PV(2) = CalItNewtonEcf(dTime, m_dNowMJD, 2);
        m_satelliteWgs84PV(3) = CalItNewtonEcf(dTime, m_dNowMJD, 3);
        m_satelliteWgs84PV(4) = CalItNewtonEcf(dTime, m_dNowMJD, 4);
        m_satelliteWgs84PV(5) = CalItNewtonEcf(dTime, m_dNowMJD, 5);
    }
    //当前j2000位置
    m_stNowPos(0) = CalItNewton(dTime, m_dNowMJD, 0);
    m_stNowPos(1) = CalItNewton(dTime, m_dNowMJD, 1);
    m_stNowPos(2) = CalItNewton(dTime, m_dNowMJD, 2);
    m_stNowPos(3) = CalItNewton(dTime, m_dNowMJD, 3);
    m_stNowPos(4) = CalItNewton(dTime, m_dNowMJD, 4);
    m_stNowPos(5) = CalItNewton(dTime, m_dNowMJD, 5);
    ScenePos tmpPos;
    tmpPos.dX = m_stNowPos(0);
    tmpPos.dY = m_stNowPos(1);
    tmpPos.dZ = m_stNowPos(2);

    Math::CVector pos = m_stNowPos.slice(0,2);
    Math::CVector vPos = m_stNowPos.slice(3,5);

    for(auto one:m_vSensor)
    {
        dynamic_cast<ISensor*>(one)->SetDistance(pos.Length()-6000.137e3);
    }
    Math::CVector rZ = -pos;
    Math::CVector rY = vPos;

    rY = Math::CVecMat::Cross(rZ , rY);
    Math::CVector rX = Math::CVecMat::Cross(rY,rZ);

    rX.Normalize();
    rY.Normalize();
    rZ.Normalize();

    /// 设置矩阵
    Math::CMatrix rotate(3,3);
    rotate.SetRow(0,rX);
    rotate.SetRow(1,rY);
    rotate.SetRow(2,rZ);

    /// 更新卫星的位置和旋转矩阵
    m_pSatellite->SetAttitude(rotate);
    m_pSatellite->SetPos(tmpPos);
    if (hasEcfPosition)
    {
        double dL, dB, dH;
        GisMath::XYZ2LBH(m_satelliteWgs84PV(0), m_satelliteWgs84PV(1), m_satelliteWgs84PV(2), dL, dB, dH);
        tmpPos.dX = dL * DR2D;
        tmpPos.dY = dB * DR2D;
        tmpPos.dZ = 0;
    }
    std::lock_guard<std::mutex> lock(m_displayMutex);
    if (m_displayRetired)
        return;
    if (hasEcfPosition && !m_locationLifetime.expired())
        m_pSatellitShow2D->SetGeoPos(tmpPos);
    if (m_hasEcfPosition != hasEcfPosition)
    {
        m_hasEcfPosition = hasEcfPosition;
        m_displayDirty = true;
    }
}

void CSatelliteShow::OribitColorChanged()
{
    m_pOribit->SetColor(m_sColor);
    std::lock_guard<std::mutex> lock(m_displayMutex);
    for (auto c : m_pOribit2DList)
    {
        auto lifetime = m_oribit2DLifetimes.find(c);
        if (lifetime != m_oribit2DLifetimes.end() && !lifetime->second.expired())
        {
            auto line = c->GetDrawLine();
            line->SetColor(m_sColor);
        }
    }
}

/// 计算插值
double CSatelliteShow::CalItNewton(double *dX, double dT, int nDim)
{
    double dY[3];
    dY[0] = m_vOribit[m_nIndex-1](nDim);
    dY[1] = m_vOribit[m_nIndex](nDim);
    dY[2] = m_vOribit[m_nIndex+1](nDim);

    return(Numerical::Intpol::ItNewton(3,dX,dY,dT));
}

double CSatelliteShow::CalItNewtonEcf(double* dX, double dT, int nDim)
{
    double dY[3];
    dY[0] = m_vEcfOribit[m_nIndex - 1](nDim);
    dY[1] = m_vEcfOribit[m_nIndex](nDim);
    dY[2] = m_vEcfOribit[m_nIndex + 1](nDim);

    return(Numerical::Intpol::ItNewton(3, dX, dY, dT));
}

void CSatelliteShow::Cal2DOribit(const std::vector<Math::CVector>& vOribitInfo)
{
    if (std::this_thread::get_id() != m_layerOwnerThread)
        return;
    {
        std::lock_guard<std::mutex> lock(m_displayMutex);
        if (m_displayRetired)
            return;
        if (m_layerLifetime.expired() || m_pLayer == nullptr)
        {
            m_pLayer = nullptr;
            m_layerLifetime.reset();
            m_pOribit2DList.clear();
            m_oribit2DLifetimes.clear();
            m_displayDirty = true;
            return;
        }
    }
    std::vector<std::vector<ScenePos>> vTempList;     //线的点列表
    std::vector<ScenePos> vTemp;     //单条线点列表                   
    int len = vOribitInfo.size();
    // 始终维护二维轨迹，投影切换只改变显示。
    {
        //点处理
        for (int i = 0; i < len; i++)
        {
            double dL1, dB1, dH1;
            GisMath::XYZ2LBH(vOribitInfo[i].GetX(), vOribitInfo[i].GetY(), vOribitInfo[i].GetZ(), dL1, dB1, dH1);
            ScenePos temp1;
            temp1.dX = dL1 * DR2D;
            temp1.dY = dB1 * DR2D;
            temp1.dZ = 0;
            vTemp.push_back(temp1);
            //第二个点
            if (i + 1 < len)
            {
                double dL2, dB2, dH2;
                GisMath::XYZ2LBH(vOribitInfo[i + 1].GetX(), vOribitInfo[i + 1].GetY(), vOribitInfo[i + 1].GetZ(), dL2, dB2, dH2);
                ScenePos temp2;
                temp2.dX = dL2 * DR2D;
                temp2.dY = dB2 * DR2D;
                temp2.dZ = 0;
                if (fabs(temp1.dX - temp2.dX) > 180)   //过180
                {
                    int dInsertLon;     //切割点的经度
                    if (temp1.dX >= 0)
                        dInsertLon = 180;
                    else
                        dInsertLon = -180;
                    //切出来的第一条轨迹
                    double dBInsert = (temp2.dY - temp1.dY) / (360 - fabs(temp2.dX) - fabs(temp1.dX)) * (180 - fabs(temp1.dX)) + temp1.dY;      //切割点的纬度
                    ScenePos tempInsert;
                    tempInsert.dX = dInsertLon;
                    tempInsert.dY = dBInsert;
                    tempInsert.dZ = 0;
                    vTemp.push_back(tempInsert);
                    vTempList.push_back(vTemp);
                    vTemp.clear();
                    //切出来的第二条轨迹
                    tempInsert.dX *= -1;
                    vTemp.push_back(tempInsert);
                }
            }
            else    //最后一个点
            {
                vTempList.push_back(vTemp);
                vTemp.clear();
            }
        }
        // 计算完成后才锁定列表；所属线程保证判活后图层不会并发销毁。
        std::lock_guard<std::mutex> lock(m_displayMutex);
        if (m_displayRetired || m_pLayer == nullptr || m_layerLifetime.expired())
            return;
        for (auto it = m_pOribit2DList.begin(); it != m_pOribit2DList.end();)
        {
            auto lifetime = m_oribit2DLifetimes.find(*it);
            if (lifetime == m_oribit2DLifetimes.end() || lifetime->second.expired())
            {
                m_oribit2DLifetimes.erase(*it);
                it = m_pOribit2DList.erase(it);
            }
            else
                ++it;
        }
        for (int i = 0; i < vTempList.size(); i++)
        {
            if (m_pOribit2DList.size() <= i)    //新建
            {
                auto pOribit2D = PlotCreate::Node<IMapLine>(
                    m_pSceneGraph->GetPlot(), "IMapLine");
                // 失败节点不挂载、不登记，恢复插件后下次轨道更新可重试。
                if (pOribit2D == nullptr || pOribit2D->AsOsgSceneNode() == nullptr ||
                    pOribit2D->AsOsgSceneNode()->GetRealNode() == nullptr)
                    break;
                auto line = pOribit2D->GetDrawLine();
                line->SetLineWidth(m_oribitWidth);
                line->SetColor(m_sColor);
                pOribit2D->SetTerrainType(IMapSceneNode::ABSOLUTE_TERRAIN);
                pOribit2D->SetVisible(false);
                line->SetMultPos(vTempList[i]);
                if (m_pLayer->AddSceneNode(pOribit2D) == 0)
                    break;
                m_pOribit2DList.push_back(pOribit2D);
                m_oribit2DLifetimes[pOribit2D] = pOribit2D->AsOsgSceneNode()->GetLifetime();
            }
            else
            {
                auto line = m_pOribit2DList[i]->GetDrawLine();
                line->SetMultPos(vTempList[i]);
            }
        }
        //m_pOribit2DList的长度大于vTempList的长度时，清理掉m_pOribit2DList多余的部分
        int len1 = m_pOribit2DList.size();
        int len2 = vTempList.size();
        if (len1 > len2)
        {
            int deta = len1 - len2;
            for (int i = len1 - 1; i > len2 - 1; i--)
            {
                m_pLayer->RemoveSceneNode(m_pOribit2DList[i]);
                m_oribit2DLifetimes.erase(m_pOribit2DList[i]);
            }
            for (int i = 0; i < deta; i++)
            {
                m_pOribit2DList.pop_back();
            }
        }
        m_displayDirty = true;
    }
}

/// 创建节点
ISatellite *CreateNode(ISceneGraph *pSceneGraph, const std::string &sInterfaceName)
{
    if(sInterfaceName == S_3DSatllite)
    {
        auto satellite = new CSatelliteShow(pSceneGraph);
        if(!satellite->PrepareDependencies())
        {
            // 卫星尚未登记或初始化；依赖节点的所有权仍属于原工厂。
            delete satellite;
            return nullptr;
        }
        return satellite;
    }
    else
    {
        return(nullptr);
    }
}

bool QueryInterface(std::string& sInterfaceName)
{
    sInterfaceName = S_3DSatllite;
    return(true);
}

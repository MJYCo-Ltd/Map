#include <SceneGraph/ISceneGraph.h>
#include <Plot/NodeCreate.h>
#include <Inner/IOsgSceneNode.h>
#include <Inner/ILoadResource.h>
#include <osgEarth/VirtualProgram>
#include <VersionMathCommon.h>
#include <osgEarth/SpatialReference>
#include "Atmosphere.h"
CAtmosphere::CAtmosphere(ISceneGraph* pSceneGraph)
{
    IPlot* pPlot=pSceneGraph->GetPlot();
    m_pEllipsoid = PlotCreate::Node<IEllipsoidSensor>(pPlot, "IEllipsoidSensor");
    // 必要插件缺失或节点无效时，由地图拒绝本次三维候选。
    if(m_pEllipsoid == nullptr || m_pEllipsoid->AsOsgSceneNode() == nullptr ||
       m_pEllipsoid->AsOsgSceneNode()->GetRealNode() == nullptr)
    {
        m_pEllipsoid = nullptr;
        return;
    }

    m_pEllipsoid->SetDrawType(IEllipsoidSensor::FULL_PART);
    m_pEllipsoid->SetEquator(R_Earth*1.025);
    m_pEllipsoid->SetPolar(R_Earth2*1.025);
    m_pEllipsoid->ShowLine(false);
    m_pEllipsoid->SetLatSegMents(100);
    m_pEllipsoid->MergeStateSet(ATMOSPHERE_DRAW_STATE|DONT_WRIT_DEPTH);
}

void CAtmosphere::MakeAtmosphere()
{

}

osg::Node *CAtmosphere::GetNode()
{
    return m_pEllipsoid != nullptr ?
                m_pEllipsoid->AsOsgSceneNode()->GetRealNode() : nullptr;
}

void CAtmosphere::SetVisible(bool bVisilbe)
{
    if(m_pEllipsoid != nullptr)
    {
        m_pEllipsoid->SetVisible(bVisilbe);
    }
}

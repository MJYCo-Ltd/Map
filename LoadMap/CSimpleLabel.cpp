#include "CSimpleLabel.h"
#include <Plot/SceneShape/ILine.h>
#include <Plot/SceneShape/ILabel.h>
#include <SceneGraph/ISceneGraph.h>
#include <GisMath/GisMath.h>
#include <VersionMathCommon.h>
#include <Plot/Map/IMap.h>
#include <Plot/Map/IMapLine.h>
#include <Plot/Map/IMapLocation.h>
#include <Plot/Common/ISceneCameraGroup.h>
#include <Plot/Common/ISceneScreenGroup.h>
#include <Plot/NodeCreate.h>
CSimpleLabel::CSimpleLabel(ISceneGraph* p)
{
    auto pPlot = p != nullptr ? p->GetPlot() : nullptr;
    auto pLabel = PlotCreate::Node<ILabel>(pPlot,"ILabel");
    auto pLine = PlotCreate::Node<ILine>(pPlot,"ILine");
    auto pRoot = PlotCreate::Node<IMapLocation>(pPlot,"IMapLocation");
    //ISceneScreenGroup* pCameraGroup   =   m_pSceneGraph->GetPlot()->CreateSceneGroup(SCREEN_GROUP)->AsSceneScreenGroup();
    //pCameraGroup->SetAvoid(false);
     auto pSceneGroup = PlotCreate::Group<ISceneGroup>(pPlot,STANDARD_GROUP);
     auto pCameraGroup = PlotCreate::Group<ISceneCameraGroup>(pPlot,CAMERA_GROUP);
     if(pLabel == nullptr || pLine == nullptr || pRoot == nullptr ||
        pSceneGroup == nullptr || pCameraGroup == nullptr)
         return;
     //pCameraGroup->SetRenderIndex(100);

//    ScenePixelOffset offset;
//    offset.sHeight =0;
//    offset.sWidth = 10;
//    m_pLabel->SetPixelOffset(offset);

    pLine->SetLineWidth(2);
    if(!pCameraGroup->AddSceneNode(pLabel) ||
       !pSceneGroup->AddSceneNode(pLine) ||
       !pSceneGroup->AddSceneNode(pCameraGroup))
        return;

    pRoot->SetSceneNode(pSceneGroup);
    m_pSceneGraph = p;
    m_pLabel = pLabel;
    m_pLine = pLine;
    m_pRoot = pRoot;
    m_pSceneGroup = pSceneGroup;
    m_pTarget = nullptr;
    m_bLabelChange = true;
    m_bSimpleLabelShow = true;
    m_Color.fG = m_Color.fB = 0.0;
    m_pSceneGroup->SetCanPick(true);

    m_pLabel->SetFontFillColor(m_Color);
    m_pLine->SetColor(m_Color);
    m_TX = 0;
    m_TY = 0;
    m_TZ = 0;

    m_bSelect = false;
}
CSimpleLabel::~CSimpleLabel()
{
    if(m_pSubscribedWindow != nullptr && m_pSceneGraph != nullptr &&
       m_pSceneGraph->ContainWindow(m_pSubscribedWindow))
        m_pSubscribedWindow->UnSubMessage(this);
}

void CSimpleLabel::MouseMove(MouseButtonMask, int x, int y)
{
    if(m_pRoot == nullptr || !m_bSelect)
        return;
    ScenePos mapPos;
//    m_pSceneGraph->GetMap()->ConvertCoord(x,y,mapPos,0);
    ScenePos pos;
    GisMath::LBH2XYZ(mapPos.dX*DD2R,mapPos.dY*DD2R,mapPos.dZ-1000,pos.dX,pos.dY,pos.dZ);

    //m_pRoot->SetGeoPos(mapPos);
    m_pLabel->SetPos(pos);
    m_pLine->UpdatePoint(1,pos);
//    float  fLon , fLat, fHeight;
//    m_pTarget->GetPosition(&fLon,&fLat,&fHeight);

//    double dx,dy,dz;
//    GisMath::LBH2XYZ(fLon*DD2R,fLat*DD2R,fHeight, dx,dy,dz);

    m_TX = pos.dX ;
    m_TY = pos.dY;
    m_TZ = pos.dZ;

}

IMapLocation* CSimpleLabel::getNode()
{
    return  m_pRoot;
}
void CSimpleLabel::setSimpleLabel(const char* pLabel)
{
    simpleLabel = pLabel != nullptr ? pLabel : "";
    m_CurLabel = simpleLabel;

    m_bLabelChange = true;
}
void CSimpleLabel::setComplexLabel(const char* pLabel)
{
    fullLabel = pLabel != nullptr ? pLabel : "";

    m_CurLabel = fullLabel;

    m_bLabelChange = true;
}
void CSimpleLabel::SetTarget(IPlotBase* pTarget)
{
    if(m_pRoot == nullptr)
        return;
    if(pTarget == nullptr)
    {
        m_pTarget = nullptr;
        return;
    }
    //
    ScenePos geoPos;
//    pTarget->GetPosition(&geoPos.fLon,&geoPos.fLat,&geoPos.fHeight);

    ScenePos pos1;

    GisMath::LBH2XYZ(geoPos.dX*DD2R,geoPos.dY*DD2R,geoPos.dZ,pos1.dX,pos1.dY,pos1.dZ);

    m_TargetPos = geoPos;

    ScenePos pos;
    pos.dX = pos1.dX +m_TX;
    pos.dY = pos1.dY +m_TY;
    pos.dZ = pos1.dZ +m_TZ+1000000;
    m_pLabel->SetPos(pos);

    double  fLon , fLat, fHeight;
    GisMath::XYZ2LBH(pos.dX,pos.dY,pos.dZ,fLon,fLat,fHeight);

//    MapGeoPos tPos;
//    tPos.fHeight = fHeight;
//    tPos.fLat = fLat*DR2D;
//    tPos.fLon = fLon*DR2D;
    if(m_pLine->GetMulPos().size() ==0)
    {
        m_pLine->AddPoint(0,pos1);
        m_pLine->AddPoint(1,pos);

    }
    else
    {
         m_pLine->UpdatePoint(0,pos1);
         m_pLine->UpdatePoint(1,pos);

    }
    m_pTarget = pTarget;
}
void CSimpleLabel::setColor(long uColor)
{
    if(m_pRoot == nullptr)
        return;
    if(m_LabelColor!= uColor)
    {
        m_LabelColor= uColor;
        SceneColor color;
//        color.fR = GetRValue(m_LabelColor);
//        color.fG = GetGValue(m_LabelColor);
//        color.fB = GetBValue(m_LabelColor);

        m_pLabel->SetFontFillColor(color);
    }
}

bool CSimpleLabel::JudgeID(int unSelected,unsigned int type)
{
    if(m_pRoot == nullptr || m_pSceneGraph == nullptr)
        return false;
    if(m_bSelect && type == 1)
    {
        if(m_pSubscribedWindow != nullptr && m_pSceneGraph->ContainWindow(m_pSubscribedWindow))
            m_pSubscribedWindow->UnSubMessage(this);
        m_pSubscribedWindow = nullptr;
        m_bSelect = false;
        return true;
    }
    auto pWindow = m_pSceneGraph->GetMainWindow();
    if(pWindow == nullptr)
        return false;
//    int nnID= m_pSceneGroup->PickID() ;
    if(type == 1 && !m_bSelect &&  m_pSceneGroup->PickID() == unSelected)
    {
        m_bSelect = true;
        pWindow->SubMessage(this);
        m_pSubscribedWindow = pWindow;
        return true;
    }
    else if(type == 2 &&  m_pSceneGroup->PickID() == unSelected)
    {
        if(m_pSubscribedWindow != nullptr && m_pSceneGraph->ContainWindow(m_pSubscribedWindow))
            m_pSubscribedWindow->UnSubMessage(this);
        m_pSubscribedWindow = nullptr;
        m_bSelect = false;
        if(m_bSimpleLabelShow)
            m_CurLabel = fullLabel;
        else
            m_CurLabel = simpleLabel;

        m_bSimpleLabelShow= !m_bSimpleLabelShow;
        m_bLabelChange = true;

    }
    return false;
}
void CSimpleLabel::update()
{
    if(m_pRoot == nullptr || m_pTarget == nullptr || m_bSelect)
        return;

    if(m_bLabelChange)
    {
        m_pLabel->SetText(m_CurLabel);
        m_bLabelChange= false;
    }
   ScenePos geoPos;
//   m_pTarget->GetPosition(&geoPos.fLon,&geoPos.fLat,&geoPos.fHeight);

    if(m_TargetPos != geoPos) //目标移动
    {

        ScenePos tmPos1,tmPos2;

        double x,y,z;
        GisMath::LBH2XYZ(geoPos.dX*DD2R,geoPos.dY*DD2R,geoPos.dZ, x,y,z);

        tmPos1.dX = x;
        tmPos1.dY = y;
        tmPos1.dZ = z;
        tmPos2.dX = x + m_TX;
        tmPos2.dY = y + m_TY;
        tmPos2.dZ = z + m_TZ;

        m_pLabel->SetPos(tmPos2);
        m_pLine->UpdatePoint(0,tmPos1);
        m_pLine->UpdatePoint(1,tmPos2);
    }

}

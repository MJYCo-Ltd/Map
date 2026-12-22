#include <QFileDialog>
#include <QDebug>

#include <VersionMathCommon.h>
#include <GisMath/GisMath.h>
#include <Satellite/Date.h>
#include <Satellite/SGP4.h>
#include <Satellite/CoorSys.h>
#include <SatelliteToolKit/SatelliteToolKit.h>

#include <SceneGraph/ISceneGraph.h>
#include <SceneGraph/IWindow.h>
#include <SceneGraph/IViewPort.h>
#include <Inner/IOsgSceneNode.h>
#include <Plot/Map/IMap.h>
#include <Inner/OsgExtern/IOsgMapSceneNode.h>
#include <Plot/Map/IMapLayer.h>
#include <Plot/Map/SpaceEnv/ISpaceEnv.h>
#include <Plot/Map/SpaceEnv/ISpaceBackGround.h>
#include <Plot/IPlot.h>
#include <Plot/Map/IMapLine.h>
#include <Plot/SceneShape/ILine.h>
#include <Plot/Map/IMapCoverImage.h>
#include <Plot/Common/ISceneModel.h>
#include <Plot/Map/IMapLocation.h>
#include <Plot/SceneShape/IPoint.h>
#include <Plot/SceneShape/IPolygon.h>
#include <Plot/SceneShape/IConeSensor.h>
#include <Plot/SceneShape/ISConeSensor.h>
#include <Plot/Common/ISceneFlashGroup.h>
#include <Plot/SceneShape/IEllipsoidSensor.h>
#include <Plot/SatelliteShow/ISatellite.h>
#include <Plot/Hud/IHudText.h>
#include <Plot/Hud/IHudImage.h>
#include <Plot/Hud/IHudLayout.h>
#include <Plot/SceneShape/IImage.h>
#include <Plot/Common/ISceneScaleGroup.h>
#include <Plot/Common/ISceneLodGroup.h>
#include <Plot/SceneShape/ILabel.h>
#include <Plot/Common/ISceneScreenGroup.h>
#include <Plot/Common/ISceneAttitudeGroup.h>
#include <Plot/SceneShape/IBoxSensor.h>
#include <Plot/Map/IMapPolygon3D.h>
#include <Hud/IViewHud.h>
#include <Inner/ILoadResource.h>
#include <Plot/Map/IMapObserver.h>
#include <Plot/SceneShape/IPolygon3D.h>
#include <Ability/IFlashAbility.h>
#include <ExternShape/MapPlaceNode.h>
#include <Plot/Map/IMapLine.h>
#include <Plot/Map/IMapPoint.h>
#include <Plot/Map/IMapPolygon.h>
#include <Plot/Common/ISceneVisualGroup.h>
#include <Ability/IFlatAbility.h>
#include <Plot/NodeCreate.h>

#include "mainwindow.h"
#include "ui_mainwindow.h"
#include <ExternShape/MapRectange.h>
#include <ExternShape/MapCircle.h>
#include <Tool/ITool.h>

struct MapObser:public IMapMessageObserver,public IWindowMessageObserver
{
    MapObser(ISceneGraph* pSceneGraph):m_pSceneGraph(pSceneGraph){}

    void MousePos(double dLon,double dLat,double dHeight)
    {
        pos.dX = dLon;
        pos.dY = dLat;
        pos.dZ = dHeight;
//        std::cout<<dLon<<','<<dLat<<','<<dHeight<<std::endl;
    }
//    void MouseDown(MouseButtonMask, int, int)
//    {
//        if(nullptr == pLayer)
//        {
//            pLayer = m_pSceneGraph->GetMap()->CreateLayer("HHHH");
//            auto pMapPolygon=dynamic_cast<IMapPolygon*>(m_pSceneGraph->GetPlot()->CreateSceneNode("IMapPolygon"));

//            pLayer->AddSceneNode(pMapPolygon);
//            m_pPolygon = pMapPolygon->GetDrawPolygon();
//        }

//        m_pPolygon->AddPoint(m_pPolygon->GetCount()-1,pos);
//    }
private:
    ScenePos pos;
    IMapLayer* pLayer=nullptr;
    ISceneGraph* m_pSceneGraph;
    IPolygon*    m_pPolygon;
};

class SubPointPick: public PickMessage
{
public:
    void PickID(unsigned int unID,unsigned int)
    {
//        qDebug()<<unID;
    }
};

MainWindow::MainWindow(QWidget *parent) :
    QMainWindow(parent),
    ui(new Ui::MainWindow)
{
    startTimer(100);
    ui->setupUi(this);
    ui->mainToolBar->show();
}

MainWindow::~MainWindow()
{
    SetSecenGraph(nullptr);
    delete ui;
}

void MainWindow::SetSecenGraph(ISceneGraph *pSceneGraph)
{
    if(m_pSceneGraph == pSceneGraph)
        return;

    if(m_pSceneGraph != nullptr)
    {
        if(m_pSceneGraph->GetMap() != nullptr && m_pMapObserver)
            m_pSceneGraph->GetMap()->UnSubMessage(m_pMapObserver.get());
        if(m_pSceneGraph->GetMainWindow() != nullptr && m_pMapObserver)
            m_pSceneGraph->GetMainWindow()->UnSubMessage(m_pMapObserver.get());
        if(m_pSceneGraph->GetTool() != nullptr && m_pPickObserver)
            m_pSceneGraph->GetTool()->UnSubPickMessage(m_pPickObserver.get());
    }
    m_pPickObserver.reset();
    m_pMapObserver.reset();
    m_pTrackNode = nullptr;
    m_trackNodeLifetime.reset();
    m_pLayer = nullptr;
    m_layerLifetime.reset();
    m_drawingLayerCreationAttempted = false;
    m_pTestNode.reset();
    m_pTestNode1.reset();
    m_testNodeLifetime.reset();
    m_testNode1Lifetime.reset();
    m_listNode.clear();
    m_pPersonInfo = nullptr;
    m_pPoint = nullptr;
    m_pLine = nullptr;
    m_pModel = nullptr;
    pVisualGroup = nullptr;
    pMapLocation1 = nullptr;
    m_pSceneGraph = pSceneGraph;
    if(m_pSceneGraph != nullptr && m_pSceneGraph->GetMap())
    {
        m_pMapObserver = std::make_unique<MapObser>(m_pSceneGraph);
        auto pWindow = m_pSceneGraph->GetMainWindow();
        if(pWindow != nullptr)
            pWindow->SubMessage(m_pMapObserver.get());
        m_pSceneGraph->GetMap()->SubMessage(m_pMapObserver.get());
        m_pSceneGraph->GetMap()->SetEarthSelfRotate(false);
        if(pWindow != nullptr && pWindow->GetMainViewPoint() != nullptr)
            pWindow->GetMainViewPoint()->HomeViewPoint();
        // m_pSceneGraph->GetMap()->GetSpaceEnv()->SetVisible(false);
//        m_pSceneGraph->GetMap()->GetSpaceEnv()->ShowSpaceBackGround(false);
       m_pSceneGraph->GetMap()->OpenLight(false);
       m_pSceneGraph->GetMap()->SetShowAtmosphere(false);
    }
}

void MainWindow::timerEvent(QTimerEvent *event)
{
    static int nIndex{};
    if(m_pTestNode && !m_testNodeLifetime.expired())
    {
        QString sImagePath=QString("Image/Mine/%1.png").arg((nIndex++%74) + 1);
        m_pTestNode->SetImagePath(sImagePath.toStdString());
        m_pTestNode->SetText(sImagePath.toStdString());
    }
    if(m_pTestNode1 && !m_testNode1Lifetime.expired())
    {
        SceneColor color;
        color.fG = color.fB = 0.f;
        color.fR = float(nIndex++%74)/74;
        m_pTestNode1->SetColor(color);
    }
}

void MainWindow::on_actionchange_triggered()
{
    auto pMap = m_pSceneGraph != nullptr ? m_pSceneGraph->GetMap() : nullptr;
    if (pMap == nullptr)
        return;
    // 以已生效类型决定请求，连续点击不维护另一份切换状态。
    pMap->ChangeMapType(pMap->GetMapType() == MAP_2D ? MAP_3D : MAP_2D);
}

bool MainWindow::AddToDrawingLayer(IMapSceneNode* pNode)
{
    if(pNode == nullptr || m_pSceneGraph == nullptr)
        return false;
    if(m_pLayer == nullptr || m_layerLifetime.expired())
    {
        m_pLayer = nullptr;
        m_layerLifetime.reset();
        if(m_drawingLayerCreationAttempted)
            return false;
        auto pMap = m_pSceneGraph->GetMap();
        if(pMap == nullptr)
            return false;
        m_drawingLayerCreationAttempted = true;
        auto pLayer = pMap->CreateLayer("Test");
        if(pLayer == nullptr)
            return false;
        auto lifetime = pLayer->GetLifetime();
        if(lifetime.expired())
            return false;
        m_pLayer = pLayer;
        m_layerLifetime = lifetime;
    }
    return m_pLayer->AddSceneNode(pNode) != 0;
}

void MainWindow::on_action_triggered()
{
    auto pMap = m_pSceneGraph != nullptr ? m_pSceneGraph->GetMap() : nullptr;
    if(pMap == nullptr)
        return;
    auto pPlot = m_pSceneGraph->GetPlot();
    int nX(width() / 2), nY(height() / 2);
    ScenePos pos;
    qDebug() << nX << ',' << nY;
    m_pSceneGraph->GetMap()->ConvertCoord(nX, nY, pos, 0);
    m_pSceneGraph->GetMap()->ConvertCoord(nX, nY, pos, 1);
    qDebug() << nX << ',' << nY;
    pos.dX += 1.;

    m_drawingLayerCreationAttempted = false;
    TestGroup();
    TestHud();
    m_pSceneGraph->GetMap()->OpenLight(true);
    ScenePos pos11;
    pos11.dX = 126.0;
    pos11.dY = 45.6;
    pos11.dZ = 10;

    SceneColor color11;
    color11.fR = 1.0;
    color11.fG = 0.0;
    color11.fB = 0.0;
    color11.fA = 0.5;

    auto pShapeGroup = PlotCreate::Group<ISceneGroup>(pPlot, STANDARD_GROUP);
    auto pShapeLocation = PlotCreate::Node<IMapLocation>(pPlot, "IMapLocation");
    if(pShapeGroup != nullptr && pShapeLocation != nullptr)
    {
        bool hasShape = false;
        CMapCircle circle(m_pSceneGraph);
        if(circle.GetMapSceneNode() != nullptr)
        {
            circle.SetCenter(pos11);
            circle.SetRadius(100000);
            circle.SetColor(color11);
            hasShape = pShapeGroup->AddSceneNode(circle.GetMapSceneNode());
        }

        CMapRectange rectangle(m_pSceneGraph);
        if(rectangle.GetMapSceneNode() != nullptr)
        {

            ScenePos pos21;
            pos11.dX = 126.0;
            pos11.dY = 35.6;
            pos11.dZ = 10000;

            pos21.dX = 116.0;
            pos21.dY = 40.6;
            pos21.dZ = 10000;
            rectangle.SetPos1(pos11);
            rectangle.SetPos2(pos21);

            color11.fR = 1.0;
            color11.fG = 1.0;
            color11.fB = 0.0;
            rectangle.SetColor(color11);
            hasShape = pShapeGroup->AddSceneNode(rectangle.GetMapSceneNode()) || hasShape;
        }
        if(hasShape)
        {
            pShapeLocation->SetSceneNode(pShapeGroup);
            auto pShapeLayer = pMap->CreateLayer("test");
            if(pShapeLayer != nullptr)
                pShapeLayer->AddSceneNode(pShapeLocation);
        }
    }

    SceneColor color;

    auto pSpaceEnv = pMap->GetSpaceEnv();
    if(ReadMapState(pMap).Is3D() && pSpaceEnv != nullptr)
    {
        /// 标绘卫星
        auto pSatellite = PlotCreate::Node<ISatellite>(pPlot, "ISatellite");
        if(pSatellite != nullptr)
        {

            pSatellite->SetName("卫星");
            pSatellite->SetScale(10000.);
            pSatellite->SetPicPath("Image/ship.png");
            //        IFlashAbility* pFLash = pSatellite->GetOrCreateAbility(FLASH_ABILITY)->AsFlashAbility();
            //        color.fB = 1.0f;
            //        pFLash->SetFlashColor(color);
            //        pFLash->SetFlash(true);
            CDate mjBein(2021, 4, 6, 12, 0, 0);
            Satellite::CSGP4 spg41("1 24792U 97020A 15295.80870870 .00000395 00000-0 13414-3 0  9995",
                                   "2 24792 86.4009 210.8757 0002055 81.6361 278.5068 14.34222478966712");

            double dMJD = spg41.GetTLEEpoch();
            CDate temedata(dMJD);
            std::cout << temedata;
            std::vector<Math::CVector> vPos;
            std::vector<double> vTime;
            Math::CVector vPV;

            vTime.reserve(86400);
            vPos.reserve(86400);
            for(int i = 0; i < 86400; i += 300)
            {
                vPV = spg41.CalPV(dMJD + i * SECDAY);
                vTime.push_back(dMJD + i * SECDAY);
                vPos.push_back(vPV);
            }

            /// 转到地固系下
            Math::CVector vECF;
            CCoorSys::TEME2ECF(dMJD, vPos[0], vECF);
            PV satPV;
            satPV.stP.dX = vECF(0);
            satPV.stP.dY = vECF(1);
            satPV.stP.dZ = vECF(2);

            satPV.stV.dX = vECF(3);
            satPV.stV.dY = vECF(4);
            satPV.stV.dZ = vECF(5);

            Pos satPRY, rPos;

            ScenePos testPos;
            Math::CVector vOther;
            GisMath::XYZ2LBH(vECF.slice(0, 2), vOther);

            vOther(1) += 10 * DD2R;
            vOther(2) = 0;
            //    IMapLocation* pEarthLocationTest = dynamic_cast<IMapLocation*>(m_pSceneGraph->GetPlot()->CreateSceneNode("IMapLocation"));
            //    testPos.fX = vOther(0)*DR2D;
            //    testPos.fY = vOther(1)*DR2D;
            //    testPos.fZ = 0;
            //    pEarthLocationTest->SetGeoPos(testPos);
            //    pEarthLocationTest->SetSceneNode(pPoint);
            //    m_pLayer->AddSceneNode(pEarthLocationTest);

            GisMath::LBH2XYZ(vOther(0), vOther(1), vOther(2), rPos.dX, rPos.dY, rPos.dZ);
            CalPRY(satPV, rPos, Rota_RYP, satPRY);
            SceneAttitude attitude;
            attitude.dRoll = satPRY.dX * DR2D;
            attitude.dPitch = satPRY.dY * DR2D;
            attitude.dYaw = satPRY.dZ * DR2D;

            pSatellite->SetJ2000Oribit(vTime, vPos);
            pSatellite->SetModelPath("Model/SJ-2/shixian-2.flt");
            pSpaceEnv->OpenLight(false);

            auto pSatelliteSensor = PlotCreate::Node<IConeSensor>(pPlot, "IConeSensor");
            color.fG = 1.f;
            color.fA = 1.f;
            pSatellite->SetOribitColor(color);
            if(pSatelliteSensor != nullptr)
            {
                pSatelliteSensor->SetAngle(1.f);
                //        pSatelliteSensor->SetHAngle(.4f);
                //        pSatelliteSensor->SetVAngle(1.f);
                pSatelliteSensor->SetColor(color);
                pSatellite->AddSensor(0, pSatelliteSensor);
            }
            pSatellite->UpdateData(dMJD);
            bool satelliteAdded = pSpaceEnv->AddSceneNode(pSatellite);

            m_pSceneGraph->GetMap()->UpdateDate(dMJD);

            if(satelliteAdded && pSatelliteSensor != nullptr)
            {
                auto pOsgTrackNode = dynamic_cast<IOsgSceneNode*>(pSatelliteSensor);
                auto lifetime = pOsgTrackNode != nullptr ? pOsgTrackNode->GetLifetime() : std::weak_ptr<void>();
                if(!lifetime.expired())
                {
                    m_pTrackNode = pSatelliteSensor;
                    m_trackNodeLifetime = lifetime;
                }
            }
        }
    }
    PlotMap();
    LodPlot();
    LoadQingxie();
    m_drawingLayerCreationAttempted = false;
}
void MainWindow::on_action_2_triggered()
{
//    m_pSceneGraph->GetMainWindow()->GetMainViewPoint()->HomeViewPoint();
//    return;
//    SceneColor color;
//    color.fG=color.fB=0.0f;
//    pSatellite->SetOribitColor(color);
//    SceneImageSize size;
//    size.unHeight = size.unWidth = 100;
//    pImage->SetImageSize(size);
//    pFlash->SetFlash(!pFlash->IsFlash());
//    pEarthLocation->SetVisible(!pEarthLocation->IsVisible());
//    pHudLayout->RemoveHudNode(pHudText);
//    m_pSceneGraph->GetMainWindow()->GetMainViewPoint()->GetHud()->AddHudNode(pHudText);
//    pEarthLocation->SetVisible(!pEarthLocation->IsVisible());
    if(pVisualGroup != nullptr && pMapLocation1 != nullptr)
        pVisualGroup->RemoveSceneNode(pMapLocation1);
//    SceneViewPoint viewPoint;
//    viewPoint.stPos.dX = 108.78107;
//    viewPoint.stPos.dY = 34.11611;
//    viewPoint.fDistance = 1000;
//    viewPoint.fAzimuth = 0;
//    viewPoint.fElev = 80;
//    m_pSceneGraph->GetMainWindow()->GetMainViewPoint()->SetViewPoint(viewPoint,15u);
}

void MainWindow::on_action_3_triggered()
{
    if(m_pSceneGraph == nullptr)
        return;
    auto pTool = m_pSceneGraph->GetTool();
    if(pTool == nullptr)
        return;
    auto pTrackLifetime = m_trackNodeLifetime.lock();
    if(!pTrackLifetime || m_pTrackNode == nullptr)
        return;
    auto pSensor = dynamic_cast<ISensor*>(m_pTrackNode);
    if(pSensor == nullptr)
        return;
    if(pTool->CurrentTool() != "IPointPick" && !pTool->SelecteTool("IPointPick"))
        return;
    pSensor->SetEffects(ISensor::UNIFORM_MOTION);
    if(m_pPickObserver == nullptr)
    {
        m_pPickObserver = std::make_unique<SubPointPick>();
        pTool->SubPickMessage(m_pPickObserver.get());
    }
//    nTimerID = startTimer(100);
}

int g_nTest=0;
void MainWindow::on_action_4_triggered()
{
    auto pWindow = m_pSceneGraph != nullptr ? m_pSceneGraph->GetMainWindow() : nullptr;
    auto pViewPort = pWindow != nullptr ? pWindow->GetMainViewPoint() : nullptr;
    if(pViewPort == nullptr)
        return;

    if(g_nTest > IViewPort::VERTICAL_SPLIT)
    {
        g_nTest = 0;
        pViewPort->OpenStereo(false);
    }
    else
    {
        pViewPort->SetStereoMode(IViewPort::StereoType(g_nTest));
        ++g_nTest;
        pViewPort->OpenStereo(true);
    }

}

/// 增加帧率
void MainWindow::on_action_5_triggered()
{
    auto pWindow = m_pSceneGraph != nullptr ? m_pSceneGraph->GetMainWindow() : nullptr;
    if(pWindow != nullptr)
        pWindow->SetFrameRate(100);
}

/// 降低帧率
void MainWindow::on_action_6_triggered()
{
    auto pWindow = m_pSceneGraph != nullptr ? m_pSceneGraph->GetMainWindow() : nullptr;
    if(pWindow != nullptr)
        pWindow->SetFrameRate(10);
}

void MainWindow::PlotMap()
{
    if(m_pSceneGraph == nullptr)
        return;
    auto pPlot = m_pSceneGraph->GetPlot();
    ScenePos pos;

    pos.dX = -121.5;
    pos.dY = 25;
    pos.dZ = 1050;
    SceneColor color;
    color.fG = .0f;
    color.fB = .0f;

    /// 绘制线
    auto m_pLine = PlotCreate::Node<IMapLine>(pPlot, "IMapLine");
    if(m_pLine != nullptr)
    {
        pos.dX = 122.8;
        pos.dY = 26.8;
        m_pLine->GetDrawLine()->AddPoint(pos);
        pos.dX = 122.82;
        pos.dY = 26.82;
        m_pLine->GetDrawLine()->AddPoint(pos);
        pos.dX = 122.83;
        pos.dY = 26.84;
        m_pLine->GetDrawLine()->AddPoint(pos);
        pos.dX = 122.84;
        pos.dY = 26.83;
        m_pLine->GetDrawLine()->AddPoint(pos);
        pos.dX = 122.84;
        pos.dY = 26.83;
        m_pLine->GetDrawLine()->AddPoint(pos);
        pos.dX = 122.85;
        pos.dY = 26.84;
        m_pLine->GetDrawLine()->AddPoint(pos);
        pos.dX = 122.85;
        pos.dY = 27;
        m_pLine->GetDrawLine()->AddPoint(pos);
        pos.dX = 123;
        pos.dY = 27.6;
        m_pLine->GetDrawLine()->AddPoint(pos);
        m_pLine->GetDrawLine()->SetColor(color);
        m_pLine->GetDrawLine()->SetLineWidth(2.f);
        //    m_pLine->GetDrawLine()->OpenGlow(false);
        m_pLine->SetTerrainType(IMapSceneNode::RELATIVE_TERRAIN);
        AddToDrawingLayer(m_pLine);
    }

    /// 绘制区域
    auto m_pPolygon = PlotCreate::Node<IMapPolygon>(pPlot, "IMapPolygon");
    if(m_pPolygon != nullptr)
    {
        pos.dX = -10;
        pos.dY = 0;
        m_pPolygon->GetDrawPolygon()->AddPoint(pos);
        pos.dX = 10;
        pos.dY = 0;
        m_pPolygon->GetDrawPolygon()->AddPoint(pos);
        pos.dX = 10;
        pos.dY = 27;
        m_pPolygon->GetDrawPolygon()->AddPoint(pos);
        pos.dX = -10;
        pos.dY = 27;
        m_pPolygon->GetDrawPolygon()->AddPoint(pos);
        m_pPolygon->GetDrawPolygon()->SetColor(color);
        m_pPolygon->SetTerrainType(IMapSceneNode::RELATIVE_TERRAIN);
        m_pPolygon->GetDrawPolygon()->ShowOutLine(true);
        AddToDrawingLayer(m_pPolygon);
    }
    pos.dX = -10;
    pos.dY = 27;

    /// 绘制地图上的点
    auto pMapLocation = PlotCreate::Node<IMapLocation>(pPlot, "IMapLocation");
    auto pBoxSensor = PlotCreate::Node<IBoxSensor>(pPlot, "IBoxSensor");
    color.fA = .1f;
    if(pMapLocation != nullptr && pBoxSensor != nullptr)
    {
        pMapLocation->SetGeoPos(pos);

        pMapLocation->SetSceneNode(pBoxSensor);
        pBoxSensor->SetDistance(10000);
        pBoxSensor->SetColor(color);
        pBoxSensor->ShowFace(true);
        pBoxSensor->ShowLine(true);
        pBoxSensor->SetShowBack(false);
        AddToDrawingLayer(pMapLocation);
    }

    ///绘制地图元素
    color.fG = color.fB = 1.f;
    color.fA = 1.f;
    pos.dX += 1.0f;
    auto m_pPoint = PlotCreate::Node<IMapPoint>(pPlot, "IMapPoint");
    if(m_pPoint != nullptr)
    {
        m_pPoint->GetDrawPoint()->AddPoint(0, pos);
        m_pPoint->GetDrawPoint()->SetColor(color);
        m_pPoint->GetDrawPoint()->SetPointSize(50.f);
        m_pPoint->GetDrawPoint()->SetImage("Image/China.png");
        m_pPoint->SetTerrainType(IMapSceneNode::ABSOLUTE_TERRAIN);
        AddToDrawingLayer(m_pPoint);
    }

    auto m_pPolygon3D = PlotCreate::Node<IMapPolygon3D>(pPlot, "IMapPolygon3D");
    if(m_pPolygon3D != nullptr)
    {

        pos.dX = 123;
        pos.dY = 27;
        m_pPolygon3D->GetDrawPolygon()->AddPoint(pos);
        pos.dX = 124;
        pos.dY = 27;
        m_pPolygon3D->GetDrawPolygon()->AddPoint(pos);
        pos.dX = 124;
        pos.dY = 28;
        m_pPolygon3D->GetDrawPolygon()->AddPoint(pos);
        pos.dX = 123.5;
        pos.dY = 29;
        m_pPolygon3D->GetDrawPolygon()->AddPoint(pos);
        pos.dX = 123;
        pos.dY = 28;
        m_pPolygon3D->GetDrawPolygon()->AddPoint(pos);
        color.fR = 1.f;
        color.fA = 0.6f;
        m_pPolygon3D->GetDrawPolygon()->SetColor(color);
        m_pPolygon3D->GetDrawPolygon()->SetHeight(100000);
        m_pPolygon3D->SetTerrainType(IMapSceneNode::ABSOLUTE_TERRAIN);
        m_pPolygon3D->GetDrawPolygon()->ShowBottom(false);
        AddToDrawingLayer(m_pPolygon3D);
    }
    color.fR = 1.f;
    color.fA = 0.6f;

    /// 添加
    auto pNewMapLocation1 = PlotCreate::Node<IMapLocation>(pPlot, "IMapLocation");
    auto pNewVisualGroup = PlotCreate::Group<ISceneVisualGroup>(pPlot, VISUAL_GROUP);
    auto pRoot = m_pSceneGraph->GetRoot();

    pos.dX = 122.85;
    pos.dY = 26.84;
    pos.dZ -= 400;
    //    ISceneNode *pModel = m_pSceneGraph->GetPlot()->LoadSceneNode("F:/BaiduNetdiskDownload/xian/Data/out.osgb",false);
    //    pModel->SetCanPick(true);
    SceneViewPoint viePoint;
    viePoint.fAzimuth = 0;
    viePoint.fDistance = 10000;
    viePoint.stPos = pos;
    viePoint.stPos.dY -= 0.005;
    if(pNewMapLocation1 != nullptr && pNewVisualGroup != nullptr && pRoot != nullptr)
    {
        pNewMapLocation1->SetGeoPos(pos);
        pNewVisualGroup->SetViewPoint(viePoint);
        if(pNewVisualGroup->AddSceneNode(pNewMapLocation1))
        {
            //    pMapLocation1->SetSceneNode(pModel);
            if(pRoot->AddSceneNode(pNewVisualGroup))
            {
                if(AddToDrawingLayer(pNewMapLocation1))
                {
                    pMapLocation1 = pNewMapLocation1;
                    pVisualGroup = pNewVisualGroup;
                }
                else
                {
                    pRoot->RemoveSceneNode(pNewVisualGroup);
                    pNewVisualGroup->RemoveSceneNode(pNewMapLocation1);
                }
            }
            else
                pNewVisualGroup->RemoveSceneNode(pNewMapLocation1);
        }
    }

    auto pSCone = PlotCreate::Node<ISConeSensor>(pPlot, "ISConeSensor");
    auto pAttitude = PlotCreate::Group<ISceneAttitudeGroup>(pPlot, ATTITUDE_GROUP);
    auto pMapLocation2 = PlotCreate::Node<IMapLocation>(pPlot, "IMapLocation");
    if(pSCone != nullptr && pAttitude != nullptr && pMapLocation2 != nullptr)
    {
        pSCone->SetColor(color);
        pSCone->SetHAngle(15);
        pSCone->SetVAngle(25);
        pSCone->SetDistance(viePoint.fDistance);
        pSCone->ShowLine(true);
        pSCone->ShowFace(true);
        pSCone->SetEffects(ISConeSensor::UNIFORM_MOTION);

        if(pAttitude->AddSceneNode(pSCone))
        {
            SceneAttitude attitude;
            attitude.dRoll = -90;
            attitude.dYaw = -viePoint.fAzimuth;
            attitude.dPitch = -viePoint.fElev;
            pAttitude->SetAttitude(attitude);
            pMapLocation2->SetGeoPos(viePoint.stPos);
            pMapLocation2->SetSceneNode(pAttitude);
            AddToDrawingLayer(pMapLocation2);
        }
    }

    /// clh
    ScenePos poss;
    poss.dX = 30;
    poss.dY = 30;
    poss.dZ = 0;
    auto pNewImage = PlotCreate::Node<IImage>(pPlot, "IImage");
    auto pAutoImage1 = PlotCreate::Group<ISceneScaleGroup>(pPlot, SCALE_GROUP);
    auto pMapLocationCLH = PlotCreate::Node<IMapLocation>(pPlot, "IMapLocation");
    if(pNewImage != nullptr && pAutoImage1 != nullptr && pMapLocationCLH != nullptr)
    {
        pNewImage->SetImagePath("Image/ship.png");
        SceneImageSize stSize;
        stSize.unWidth = stSize.unHeight = 100;
        pNewImage->SetImageSize(stSize);
        pAutoImage1->SetAutoScal(true);
        if(pAutoImage1->AddSceneNode(pNewImage))
        {

            pMapLocationCLH->SetGeoPos(poss);
            pMapLocationCLH->SetSceneNode(pAutoImage1);
            AddToDrawingLayer(pMapLocationCLH);
        }
    }

    auto pCoverImage = PlotCreate::Node<IMapCoverImage>(pPlot, "IMapCoverImage");
    if(pCoverImage != nullptr)
    {
        ScenePos lu, rb;
        lu.dX = 114.50;
        lu.dY = 38.05, lu.dZ = 10;
        rb.dX = 114.52;
        rb.dY = 38.00, rb.dZ = 10;
        pCoverImage->SetBound(lu, rb, "D:/1.png");
        AddToDrawingLayer(pCoverImage);
    }
}

void MainWindow::LodPlot()
{
    if(m_pSceneGraph == nullptr)
        return;
    auto pPlot = m_pSceneGraph->GetPlot();
    if(pPlot == nullptr)
        return;
    auto pNewImage = PlotCreate::Node<IImage>(pPlot, "IImage");
    auto pAutoImage1 = PlotCreate::Group<ISceneScaleGroup>(pPlot, SCALE_GROUP);
    auto pNewImage1 = PlotCreate::Node<IImage>(pPlot, "IImage");
    auto pAutoImage2 = PlotCreate::Group<ISceneScaleGroup>(pPlot, SCALE_GROUP);
    auto pLod = PlotCreate::Group<ISceneLodGroup>(pPlot, LOD_GROUP);
    ISceneNode* pModel = pPlot->LoadSceneNode("Model/Missile/Missile_07.3ds");
    auto pAutoModel = PlotCreate::Group<ISceneScaleGroup>(pPlot, SCALE_GROUP);
    auto pEarthLocation1 = PlotCreate::Node<IMapLocation>(pPlot, "IMapLocation");
    if(pNewImage == nullptr || pAutoImage1 == nullptr || pNewImage1 == nullptr || pAutoImage2 == nullptr ||
       pLod == nullptr || pModel == nullptr || pAutoModel == nullptr || pEarthLocation1 == nullptr)
        return;
    pNewImage->SetImagePath("Image/ship.png");
    SceneImageSize stSize;
    stSize.unWidth = stSize.unHeight = 100;
    pNewImage->SetImageSize(stSize);
    pAutoImage1->SetAutoScal(true);
    if(!pAutoImage1->AddSceneNode(pNewImage))
        return;

    pNewImage1->SetImagePath("Image/ship.png");
    SceneColor blueColor;
    blueColor.fB = blueColor.fR = 0.f;
    pNewImage1->SetColor(blueColor);

    pAutoImage2->SetAutoScal(true);
    if(!pAutoImage2->AddSceneNode(pNewImage1))
        return;

    if(!pLod->AddSceneNode(pAutoImage1) || !pLod->AddSceneNode(pAutoImage2))
        return;

    pAutoModel->SetAutoScal(false);
    pAutoModel->SetScal(10000);
    if(!pAutoModel->AddSceneNode(pModel) || !pLod->AddSceneNode(pAutoModel))
        return;

    std::vector<float> vLevelInfo;
    vLevelInfo.push_back(1e7);
    vLevelInfo.push_back(1e5);

    pLod->SetLevelsInfo(vLevelInfo);

    ScenePos pos;
    pos.dX = 122.84;
    pos.dY = 26.83;
    pos.dZ = 1000.f;
    pEarthLocation1->SetSceneNode(pLod);
    pEarthLocation1->SetGeoPos(pos);
    AddToDrawingLayer(pEarthLocation1);
}

void MainWindow::TestGroup()
{
    if(m_pSceneGraph == nullptr)
        return;
    SceneColor color;
    color.fG = color.fB = 0.f;
    auto pTestNode = std::make_unique<CPlaceNode>(m_pSceneGraph);
    if(pTestNode->GetLocationNode() != nullptr)
    {
        pTestNode->SetPos(10, 10, 10);
        pTestNode->SetImagePath("Image/Mine/1.png");
        pTestNode->SetText("Hello world");
        pTestNode->SetColor(color);
        if(AddToDrawingLayer(pTestNode->GetLocationNode()))
        {
            auto pOsgNode = dynamic_cast<IOsgSceneNode*>(pTestNode->GetLocationNode());
            m_testNodeLifetime = pOsgNode != nullptr ? pOsgNode->GetLifetime() : std::weak_ptr<void>();
            m_pTestNode = std::move(pTestNode);
        }
    }

    color.fR = color.fB = 0.f;
    color.fG = 1.f;
    CPlaceNode placeNode(m_pSceneGraph);
    if(placeNode.GetLocationNode() != nullptr)
    {
        placeNode.SetPos(120., 34., 10);
        placeNode.SetImagePath("Image/Mine/1.png");
        placeNode.SetColor(color);
        placeNode.SetText("next dfdlj");
        AddToDrawingLayer(placeNode.GetLocationNode());
    }

    auto pTestNode1 = std::make_unique<CPlaceNode>(m_pSceneGraph);
    if(pTestNode1->GetLocationNode() != nullptr)
    {
        pTestNode1->SetPos(130., 34., 10);
        pTestNode1->SetImagePath("Image/Mine/1.png");
        pTestNode1->SetColor(color);
        pTestNode1->SetText("sdweedfeeff dfdlj");
        if(AddToDrawingLayer(pTestNode1->GetLocationNode()))
        {
            auto pOsgNode = dynamic_cast<IOsgSceneNode*>(pTestNode1->GetLocationNode());
            m_testNode1Lifetime = pOsgNode != nullptr ? pOsgNode->GetLifetime() : std::weak_ptr<void>();
            m_pTestNode1 = std::move(pTestNode1);
        }
    }

    //    ScenePos pos;
    //    pos.fX = 120.f;
    //    pos.fY = 24.f;
    //    auto pEarthLocation = dynamic_cast<IMapLocation*>(m_pSceneGraph->GetPlot()->CreateSceneNode("IMapLocation"));
    //    auto pScreenGroup = m_pSceneGraph->GetPlot()->CreateSceneGroup(SCREEN_GROUP);
    //    pEarthLocation->SetGeoPos(pos);
    //    pEarthLocation->SetTerrainType(pEarthLocation->ABSOLUTE_TERRAIN);

    //    auto pImage = dynamic_cast<IImage*>(m_pSceneGraph->GetPlot()->CreateSceneNode("IImage"));
    //    pImage->SetImagePath("Image/ship.png");
    //    pScreenGroup->AddSceneNode(pImage);

    //    auto pLabel = dynamic_cast<ILabel*>(m_pSceneGraph->GetPlot()->CreateSceneNode("ILabel"));
    //    pScreenGroup->AddSceneNode(pLabel);

    //    pLabel->SetText("hello wolrd");
    //    ScenePixelOffset offset;
    //    offset.sHeight=0;
    //    offset.sWidth=16;
    //    pLabel->SetPixelOffset(offset);
    //    pEarthLocation->SetSceneNode(pScreenGroup);
    //    m_pLayer->AddSceneNode(pEarthLocation);
}

void MainWindow::LoadQingxie()
{
    if(m_pSceneGraph == nullptr)
        return;
    auto pPlot = m_pSceneGraph->GetPlot();
    if(pPlot == nullptr)
        return;
    ScenePos pos;
    pos.dX = 122.8;
    pos.dY = 26.8;
    pos.dZ = 100.;
    auto pEarthLocation = PlotCreate::Node<IMapLocation>(pPlot, "IMapLocation");
    auto pModel = pPlot->LoadSceneNode("Model/Tile_+005_+006/Tile_+005_+006.osgb");
    if(pEarthLocation == nullptr || pModel == nullptr)
        return;
    pEarthLocation->SetGeoPos(pos);
    pEarthLocation->SetSceneNode(pModel);
    AddToDrawingLayer(pEarthLocation);
}

class MjyTest : public IHudLayoutMouseObserver
{
  public:
    virtual void DoubleClick(const IHudLayout*) const
    {
        std::cout << "DoubleClick" << std::endl;
    }
    virtual void Move(const IHudLayout*, const HudPos& pos, int nWidth, int nHeight) const
    {
        std::cout << "Move" << pos.nX << ',' << pos.nY << ':' << nWidth << ',' << nHeight << std::endl;
    }
};

void MainWindow::TestHud()
{
    auto pWindow = m_pSceneGraph != nullptr ? m_pSceneGraph->GetMainWindow() : nullptr;
    auto pViewPort = pWindow != nullptr ? pWindow->GetMainViewPoint() : nullptr;
    auto pHud = pViewPort != nullptr ? pViewPort->GetHud() : nullptr;
    if(pHud == nullptr)
        return;
    auto pPlot = m_pSceneGraph->GetPlot();
    SceneColor color;
    auto pHudLayout = PlotCreate::Node<IHudLayout>(pPlot, "IHudLayout");

    auto pHudText = PlotCreate::Node<IHudText>(pPlot, "IHudText");
    if(pHudLayout != nullptr && pHudText != nullptr)
    {

        //    auto pHudImage = dynamic_cast<IHudImage*>(m_pSceneGraph->GetPlot()->CreateSceneNode("IHudImage"));
        //    pHudImage->SetImage("Image/ship.png");
        //    pHudLayout->AddHudNode(pHudImage);
        pHudLayout->AddHudNode(pHudText);
        pHudLayout->SetPosType(HUD_DOWN_RIGHT);
        color.fR = 1.0f;
        color.fG = 0.0f;
        color.fB = 0.0f;
        pHudText->SetText("Hello world");
        pHudText->SetColor(color);
        color.fA = 0.5f;
        color.fG = 1.0f;
        pHudLayout->SetFillColor(color);
        color.fR = color.fG = color.fB = 0.f;
        pHudText->SetOutColor(color);
        pHud->AddHudNode(pHudLayout);
    }

    ///标牌
    auto pLabel = PlotCreate::Node<IHudLayout>(pPlot, "IHudLayout");
    auto pText = PlotCreate::Node<IHudText>(pPlot, "IHudText");
    auto pText2 = PlotCreate::Node<IHudText>(pPlot, "IHudText");
    if(pLabel == nullptr || pText == nullptr || pText2 == nullptr)
        return;
    pLabel->SetLayoutType(IHudLayout::LAYOUT_VERTICAL);
    pLabel->SetPosType(HUD_FIXED);
    HudPos ScreenPos;
    ScreenPos.nX = 100;
    ScreenPos.nY = 100;
    pLabel->SetHudPos(ScreenPos);

    pText->SetText("Label");
    color.fR = 1.0f;
    color.fG = 1.0f;
    color.fB = 0.0f;
    color.fA = 1.0f;
    pText->SetColor(color);
    color.fR = 1.0f;
    color.fG = 0.0f;
    color.fB = 0.0f;
    color.fA = 0.4f;
    pLabel->SetFillColor(color);
    pLabel->AddHudNode(pText);

    pText = pText2;
    pText->SetText("label2\n 真香");
    pText->SetFont("Fonts/msyh.ttf");
    color.fR = 0.0f;
    color.fG = 1.0f;
    color.fA = 1.0f;
    pText->SetFontSize(11);
    pText->SetColor(color);
    pLabel->AddHudNode(pText);
    static MjyTest observer;
    pLabel->SubObserver(&observer);
    pHud->AddHudNode(pLabel);

    // pLabel->SetOutLineColor(color);
}

/// 测试标绘模型
void MainWindow::on_action12_triggered()
{
    if(m_pSceneGraph == nullptr)
        return;
    TestHud();
    auto pPlot = m_pSceneGraph->GetPlot();
    auto pRoot = m_pSceneGraph->GetRoot();
    auto pSceneRoot = PlotCreate::Group<ISceneGroup>(pPlot,STANDARD_GROUP);
    if(pSceneRoot == nullptr || pRoot == nullptr)
        return;
    bool hasSceneNode = false;

//    ISceneNode * pModel = m_pSceneGraph->GetPlot()->LoadSceneNode("D:/MyData/Tencent/BIMGIS_scz20201013/data/3dmodel/tree2.FBX",false);
//    ISceneNode * pModel = m_pSceneGraph->GetPlot()->LoadSceneNode("F:/zhiwu.obj",false);
//    pSceneRoot->AddSceneNode(pModel);
    SceneColor color;

//    color.fR=1.0f;
    color.fG=0.0f;
    color.fB=0.0f;
    color.fA=1.f;
    /// 绘制点
    auto pPoint = PlotCreate::Node<IPoint>(pPlot,"IPoint");
    if(pPoint != nullptr)
    {
    pPoint->SetPointSize(100.f);
//    pPoint->SetImage("Image/ship.png");


    pPoint->SetColor(color);
    ScenePos pointPos;
    pointPos.dZ = 10.f;
    pointPos.dX = 100.f;
    pPoint->AddPoint(pPoint->GetCount(), pointPos);
    pointPos.dY = 100.f;
    pPoint->AddPoint(pPoint->GetCount(), pointPos);
    pointPos.dX = 0.f;
    pPoint->AddPoint(pPoint->GetCount(), pointPos);
    //    pSceneRoot->AddSceneNode(pPoint);
    }

    /// 绘制线
    auto pLine = PlotCreate::Node<ILine>(pPlot, "ILine");
    ScenePos scenePos;
    scenePos.dZ = 10.f;
    if(pLine != nullptr)
    {
        pLine->SetColor(color);
        pLine->AddPoint(0, scenePos);

        scenePos.dX = 100.f;
        pLine->AddPoint(1, scenePos);

        scenePos.dX = 100.f;
        scenePos.dY = 100.f;
        pLine->AddPoint(2, scenePos);

        scenePos.dX = 0.f;
        pLine->AddPoint(3, scenePos);
        scenePos.dY = 0.f;
        pLine->AddPoint(4, scenePos);
        //    pSceneRoot->AddSceneNode(pLine);
        pLine->SetLineWidth(10);
        pLine->SetLineType(pLine->DOTTED_LINE);
        pLine->OpenGlow(true);
    }
    scenePos.dX = 0.f;
    scenePos.dY = 0.f;

    /// 绘制图片
    //    QImage image = QImage("E:/splash-620x300.png").convertToFormat(QImage::Format_RGBA8888);
    auto pImage = PlotCreate::Node<IImage>(pPlot, "IImage");
    color.fG = color.fB = 0.0f;
    if(pImage != nullptr)
    {
        pImage->SetImagePath("Image/Mine/1.png");
        //    RGBAData data;
        //    data.unWidth = image.width();
        //    data.unHeight = image.height();
        //    data.bFlipVertically=true;
        //    data.pRGBAData = new unsigned char[image.byteCount()]();
        //    memcpy(data.pRGBAData,image.bits(),image.byteCount());
        //    pImage->SetRGBAData(data);

        color.fG = color.fB = 0.0f;
        pImage->SetColor(color);

        SceneImageSize size;
        size.unHeight = 56;
        size.unWidth = 56;
        size.bOutSet = true;
        pImage->SetImageSize(size);
        auto pLable = PlotCreate::Node<ILabel>(pPlot, "ILabel");
        if(pLable != nullptr)
        {
            pLable->SetText("hello world");
            pLable->SetAttachNode(pImage);
        }
        hasSceneNode = pSceneRoot->AddSceneNode(pImage);
    }

    auto pVisualGroup = PlotCreate::Group<ISceneVisualGroup>(pPlot, VISUAL_GROUP);
    SceneViewPoint viePoint;
    viePoint.fAzimuth = 90;
    viePoint.fDistance = 80;
    viePoint.fElev = -30;
    scenePos.dX = -28;
    scenePos.dZ = 28;

    viePoint.stPos = scenePos;
    if(pVisualGroup != nullptr)
    {
        pVisualGroup->SetViewPoint(viePoint);
        pVisualGroup->SetPosIsGeo(false);
    }

    auto pSCone = PlotCreate::Node<ISConeSensor>(pPlot, "ISConeSensor");
    auto pAttitude = PlotCreate::Group<ISceneAttitudeGroup>(pPlot, ATTITUDE_GROUP);
    if(pSCone != nullptr && pAttitude != nullptr)
    {
        pSCone->SetColor(color);
        pSCone->SetHAngle(25);
        pSCone->SetVAngle(25);
        pSCone->SetDistance(100000);
        pSCone->ShowLine(true);
        pSCone->ShowFace(true);
        pSCone->SetEffects(ISensor::UNIFORM_MOTION);

        if(pAttitude->AddSceneNode(pSCone))
        {
            pAttitude->SetPos(viePoint.stPos);
            SceneAttitude attitude;
            attitude.dRoll = -90;
            attitude.dYaw = -viePoint.fAzimuth;
            attitude.dPitch = -viePoint.fElev;
            pAttitude->SetAttitude(attitude);
            hasSceneNode = pSceneRoot->AddSceneNode(pAttitude) || hasSceneNode;
        }
    }
    //    auto pLod = m_pSceneGraph->GetPlot()->CreateSceneGroup(LOD_GROUP)->AsSceneLodGroup();
    //    pLod->AddSceneNode(pAutoImage);

    /// 绘制多边形
    auto pPolygon = PlotCreate::Node<IPolygon>(pPlot, "IPolygon");
    if(pPolygon != nullptr && pLine != nullptr)
    {
        //    pSceneRoot->AddSceneNode(pPolygon);
        pPolygon->SetMultPos(pLine->GetMulPos());
        scenePos.dX = 50.f;
        scenePos.dY = 50.f;
        pPolygon->AddPoint(pPolygon->GetCount(), scenePos);
        pPolygon->SetColor(color);
    }
    ISceneNode* pModel = pPlot->LoadSceneNode("Model/AirPlane.ive", false);
    if(pModel != nullptr)
    {
        hasSceneNode = pSceneRoot->AddSceneNode(pModel) || hasSceneNode;
        //    pModel->SetCanPick(true);
        if(pVisualGroup != nullptr && pVisualGroup->AddSceneNode(pModel))
        {
            hasSceneNode = pSceneRoot->AddSceneNode(pVisualGroup) || hasSceneNode;
        }
    }
    //    pVisualGroup->AddSceneNode(pImage);
    auto pBox = PlotCreate::Node<IBoxSensor>(pPlot, "IBoxSensor");
    if(pBox != nullptr)
    {
        pBox->SetDistance(10);
        //    IFlatAbility* pFlatAbility = pBox->GetOrCreateAbility(FLAT_ABILITY)->AsFlatAbility();
        //    FlatArea area;
        //    area.stLeftUp.dX = -5;
        //    area.stLeftUp.dY = 5;

        //    area.stRightUp.dX = 5;
        //    area.stRightUp.dY = 5;

        //    area.stRightDown.dX = 5;
        //    area.stRightDown.dY = 0;

        //    area.stLeftDown.dX = -5;
        //    area.stLeftDown.dY = 0;
        //    pFlatAbility->AddHole(area);
        //    pBox->SetShowBack(true);
        pBox->ShowLine(true);
        //    pBox->ShowFace(false);
        //    pVisualGroup->AddSceneNode(pBox);
        //    pSceneRoot->AddSceneNode(pBox);
    }

    if(hasSceneNode)
        pRoot->AddSceneNode(pSceneRoot);
}

void MainWindow::on_BeginCapture_triggered()
{
    auto pWindow = m_pSceneGraph != nullptr ? m_pSceneGraph->GetMainWindow() : nullptr;
    auto pViewPort = pWindow != nullptr ? pWindow->GetMainViewPoint() : nullptr;
    if(pViewPort != nullptr)
        pViewPort->BeginCapture();
}

void MainWindow::on_endCapture_triggered()
{
    auto pWindow = m_pSceneGraph != nullptr ? m_pSceneGraph->GetMainWindow() : nullptr;
    auto pViewPort = pWindow != nullptr ? pWindow->GetMainViewPoint() : nullptr;
    if(pViewPort != nullptr)
        pViewPort->EndCapture();
}

void MainWindow::on_action_OpenVR_triggered()
{
#ifdef NEED_VR
    auto pWindow = m_pSceneGraph != nullptr ? m_pSceneGraph->GetMainWindow() : nullptr;
    auto pViewPort = pWindow != nullptr ? pWindow->GetMainViewPoint() : nullptr;
    if(pViewPort != nullptr)
        pViewPort->ShowOnVR();
#endif
}


void MainWindow::on_action_CloseVR_triggered()
{
#ifdef NEED_VR
    auto pWindow = m_pSceneGraph != nullptr ? m_pSceneGraph->GetMainWindow() : nullptr;
    auto pViewPort = pWindow != nullptr ? pWindow->GetMainViewPoint() : nullptr;
    if(pViewPort != nullptr)
        pViewPort->ShutDownVR();
#endif
}


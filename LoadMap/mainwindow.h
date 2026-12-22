#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <list>
#include <memory>
#include <QMainWindow>

namespace Ui {
class MainWindow;
}

class ISceneGraph;
class IMapSceneNode;
class IPersonInfo;
class IPoint;
class IMapLine;
class IModel;
class ISceneNode;
class IMapLayer;
class CPlaceNode;
class IMapLocation;
class ISceneVisualGroup;
struct MapObser;
class SubPointPick;

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow();

    void SetSecenGraph(ISceneGraph* pSceneGraph);
protected:
    void timerEvent(QTimerEvent *event);
private slots:
    void on_actionchange_triggered();

    void on_action_triggered();

    void on_action_2_triggered();

    void on_action_3_triggered();

    void on_action_4_triggered();

    void on_action_5_triggered();

    void on_action_6_triggered();

    void on_action12_triggered();

    void on_BeginCapture_triggered();

    void on_endCapture_triggered();

    void on_action_OpenVR_triggered();

    void on_action_CloseVR_triggered();

protected:
    void PlotMap();
    void LodPlot();
    void TestGroup();
    void LoadQingxie();
    void TestHud();

private:
    bool AddToDrawingLayer(IMapSceneNode*);
    Ui::MainWindow *ui;
    ISceneGraph*   m_pSceneGraph=nullptr;
    std::unique_ptr<MapObser> m_pMapObserver;
    std::unique_ptr<SubPointPick> m_pPickObserver;
    std::list<IMapSceneNode*> m_listNode;
    int nTimerID=-1;
    int m_nTimes=0;
    double dL1;
    double dA1;
    double dL2;
    double dA2;
    double dL3;
    double dA3;
    IMapLayer* m_pLayer=nullptr;
    std::weak_ptr<void> m_layerLifetime;
    bool m_drawingLayerCreationAttempted=false;
    IPersonInfo*  m_pPersonInfo=nullptr;
    IPoint*       m_pPoint = nullptr;
    IMapLine*        m_pLine = nullptr;
    IModel*       m_pModel=nullptr;
    ISceneNode*    m_pTrackNode=nullptr;
    std::weak_ptr<void> m_trackNodeLifetime;
    std::unique_ptr<CPlaceNode> m_pTestNode;
    std::unique_ptr<CPlaceNode> m_pTestNode1;
    std::weak_ptr<void> m_testNodeLifetime;
    std::weak_ptr<void> m_testNode1Lifetime;
    ISceneVisualGroup* pVisualGroup=nullptr;
    IMapLocation* pMapLocation1=nullptr;
};

#endif // MAINWINDOW_H

#include <QQuickItem>
#include <ISceneCore.h>
#include <SceneGraph/ISceneGraphManager.h>
#include "AppGlobal.h"
#include "PlotMap.h"

QAppGlobal::QAppGlobal(QObject *parent) : QObject(parent)
{
    m_pPlotMap = new CPlotMap;
    setObjectName("AppGlobal");
}

QAppGlobal::~QAppGlobal()
{
    delete m_pPlotMap;
}

/// 设置osgItem
void QAppGlobal::setOsgItem(QQuickItem *pOsgItem)
{
    m_pOsgItem = pOsgItem;
    plotALine();
}

void QAppGlobal::plotALine()
{
    auto pOsgItem = m_pOsgItem.data();
    auto core = pOsgItem ? GetSceneCore() : nullptr;
    auto manager = core ? core->GetSceneGraphManager() : nullptr;
    auto pSeneGraph = manager ? manager->FindSceneGraph(pOsgItem) : nullptr;
    m_pPlotMap->SetSceneGraph(pSeneGraph);
}

void QAppGlobal::clearPlot()
{
    m_pPlotMap->ClearLayer();
}

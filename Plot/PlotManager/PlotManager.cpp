#include <Inner/Common/ImplSceneAttitudeGroup.hpp>
#include <Inner/Common/ImplSceneFlashGroup.hpp>
#include <Inner/Common/ImplSceneLodGroup.hpp>
#include <Inner/Common/ImplSceneScaleGroup.hpp>
#include <Inner/Common/ImplSceneCameraGroup.hpp>
#include <Inner/Common/ImplSceneScreenGroup.hpp>
#include <Inner/Common/ImplSceneVisualGroup.hpp>
#include <Inner/ImplSceneModel.hpp>

#include <Plot/Common/ISceneAttitudeGroup.h>
#include <Plot/Common/ISceneFlashGroup.h>
#include <Plot/Common/ISceneLodGroup.h>
#include <Plot/Common/ISceneScaleGroup.h>
#include <Plot/Common/ISceneCameraGroup.h>
#include <Plot/Common/ISceneScreenGroup.h>
#include <Plot/Common/ISceneVisualGroup.h>
#include <Plot/Common/ISceneModel.h>

#include "MapNodeFactory.h"
#include "PlotManager.h"
#include <QThread>


CPlotManager::CPlotManager(ISceneGraph* pSceneGraph):
    IPlot(pSceneGraph)
{
    m_pCreateFactory = new CMapNodeFactory(m_pSceneGraph);
}

CPlotManager::~CPlotManager()
{
    delete m_pCreateFactory;
}

/// 根据类型创建节点
ISceneGroup *CPlotManager::CreateSceneGroup(SCENE_GROUP_TYPE emType)
{
    if(QThread::currentThread() != m_pCreateFactory->thread())
    {
        return nullptr;
    }
    ISceneGroup *pGroup(nullptr);

    switch(emType)
    {
    case ATTITUDE_GROUP:
        pGroup = new ImplSceneAttitudeGroup<ISceneAttitudeGroup>(m_pSceneGraph);
        break;
    case FLASH_GROUP:
        pGroup = new ImplSceneFlashGroup<ISceneFlashGroup>(m_pSceneGraph);
        break;
    case LOD_GROUP:
        pGroup = new ImplSceneLodGroup<ISceneLodGroup>(m_pSceneGraph);
        break;
    case SCALE_GROUP:
        pGroup = new ImplSceneScaleGroup<ISceneScaleGroup>(m_pSceneGraph);
        break;
    case CAMERA_GROUP:
        pGroup = new ImplSceneCameraGroup<ISceneCameraGroup>(m_pSceneGraph);
        break;
    case SCREEN_GROUP:
        pGroup = new ImplSceneScreenGroup<ISceneScreenGroup>(m_pSceneGraph);
        break;
    case VISUAL_GROUP:
        pGroup = new ImplSceneVisualGroup<ISceneVisualGroup>(m_pSceneGraph);
        break;
    default:
        pGroup = new ImplSceneGroup<ISceneGroup>(m_pSceneGraph);
        break;
    }

    if(!m_pCreateFactory->InsertNode(pGroup))
    {
        return nullptr;
    }

    return(pGroup);
}

/// 根据接口类型创建地图节点
ISceneNode *CPlotManager::CreateSceneNode(const std::string& csInterfaceName)
{
    return(m_pCreateFactory->CreateSceneNode(csInterfaceName));
}

/// 加载模型
ISceneNode *CPlotManager::LoadSceneNode(const std::string &sPath, bool bRef)
{
    if(QThread::currentThread() != m_pCreateFactory->thread())
    {
        return nullptr;
    }
    osg::ref_ptr<osg::Node> pOsgNode = m_pSceneGraph->ResouceLoader()->LoadNode(sPath,bRef);
    if(pOsgNode.valid())
    {
        auto pNode = new ImplSceneModel<ISceneModel>(m_pSceneGraph);
        if(!m_pCreateFactory->InsertNode(pNode))
        {
            return nullptr;
        }
        pNode->SetModel(pOsgNode.get());
        return(pNode);
    }

    return(nullptr);
}

/// 根据模型ID获取模型
ISceneNode *CPlotManager::FindNodeByID(unsigned int unPickID)
{
    return(m_pCreateFactory->FindNodeByID(unPickID));
}

/// 强制删除没用的地图节点
void CPlotManager::FreeNoUseSceneNode()
{
    m_pCreateFactory->DeleteNoUseSceneNode();
}

/// 注册可以标绘的类型
void CPlotManager::RegisterPlotType()
{
    m_pCreateFactory->InitFactory();
}

IPlot *CreatePlot(ISceneGraph *pSceneGraph)
{
    return(new CPlotManager(pSceneGraph));
}

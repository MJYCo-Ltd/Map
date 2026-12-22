#include "../IToolBase.h"
#include "ToolSelector.h"

ITool* CreateToolSelector(ISceneGraph* pSceneGraph)
{
    return(new CToolSelector(pSceneGraph));
}

CToolSelector::~CToolSelector()
{
    m_listPickMessage.Close();
    UnSelecteTool();
}

/// 注册工具
void CToolSelector::RegisterTool()
{
    m_catalog.Register("Tool", "ToolFactory.dll");
}

/// 获取所有的工具
std::vector<std::string> CToolSelector::AllTool() const
{
    return m_catalog.Interfaces();
}

/// 选择工具
bool CToolSelector::SelecteTool(const std::string &sToolID)
{
    if(sToolID.empty() || m_sCurrentToolID == sToolID)
    {
        return(false);
    }

    auto create = m_catalog.Resolve(sToolID, "CreateTool");
    if(nullptr == create)
    {
        return(false);
    }

    IToolBase* candidate = create(m_pSceneGraph, this, sToolID);
    if(nullptr == candidate)
    {
        return(false);
    }
    if(!candidate->InitTool())
    {
        candidate->ReleaseTool();
        delete candidate;
        return(false);
    }

    // 候选工具准备成功后，才释放当前工具。
    UnSelecteTool();
    m_pCurrentTool = candidate;
    m_sCurrentToolID = sToolID;
    return(true);
}

/// 取消工具
void CToolSelector::UnSelecteTool()
{
    if(nullptr != m_pCurrentTool)
    {
        m_pCurrentTool->ReleaseTool();
        delete m_pCurrentTool;
        m_pCurrentTool = nullptr;
    }
    m_sCurrentToolID.clear();
}

void CToolSelector::SubPickMessage(PickMessage* pSub)
{
    m_listPickMessage.Add(pSub);
}

void CToolSelector::UnSubPickMessage(PickMessage* pSub)
{
    m_listPickMessage.Remove(pSub);
}

void CToolSelector::PickID(unsigned int unID,unsigned int EventType)
{
    CapturePickID(unID,EventType)();
}

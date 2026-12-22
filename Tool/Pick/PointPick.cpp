#include <SceneGraph/ISceneGraph.h>
#include <SceneGraph/IWindow.h>
#include <SceneGraph/IViewPort.h>
#include <Inner/IOsgViewPoint.h>
#include <Inner/IOsgSceneNode.h>
#include <Inner/IRender.h>
#include <Inner/OsgExtern/OsgExtern.h>
#include "../ToolSelector/ToolSelector.h"
#include "PointPick.h"
#include "PickDispatch.h"

struct RttPickerCallBack:public osgEarth::Util::RTTPicker::Callback
{
    explicit RttPickerCallBack(const std::shared_ptr<PickDispatch<CPointPick>>& dispatch):
        m_dispatch(dispatch){}
    /**
     * @brief 获取到pick到的目标ID
     */
    virtual void onHit(osgEarth::ObjectID id)
    {
        m_dispatch->Dispatch(static_cast<unsigned int>(id), m_EventType);
    }

    /**
     * @brief 没有pick到目标
     */
    virtual void onMiss()
    {
        m_dispatch->Dispatch(0, m_EventType);
    }

    /**
     * @brief 是否接收消息
     */
    virtual bool accept(const osgGA::GUIEventAdapter& ea, const osgGA::GUIActionAdapter&)
    {
        if(ea.getButton()==ea.LEFT_MOUSE_BUTTON &&ea.getEventType() == ea.DOUBLECLICK)
        {
            m_EventType = 2;
            return(false);
        }
        else if(ea.getButton()==ea.LEFT_MOUSE_BUTTON && ea.getEventType() == ea.PUSH)
        {
            m_EventType = 1;
            return(true);
        }
        else
        {
            return(false);
        }
    }
    unsigned  int m_EventType = 0;      //1 单击 2双击
    std::shared_ptr<PickDispatch<CPointPick>> m_dispatch;
};


CPointPick::CPointPick(ISceneGraph *pSceneGraph, CToolSelector *pToolSelector):
    IToolBase(pSceneGraph,pToolSelector){}

CPointPick::~CPointPick()
{
    ReleaseTool();
}

/// 初始化工具
bool CPointPick::InitTool()
{
    if(m_pPicker.valid())
        return true;
    if(nullptr == m_pSceneGraph || nullptr == m_pSceneGraph->GetMainWindow() ||
       nullptr == m_pSceneGraph->SceneGraphRender())
        return false;

    auto pView = dynamic_cast<IOsgViewPoint*>(m_pSceneGraph->GetMainWindow()->GetMainViewPoint());
    auto pOsgNode = dynamic_cast<IOsgSceneNode*>(m_pSceneGraph->GetRoot());
    if(nullptr == pView || nullptr == pOsgNode ||
       nullptr == pView->GetOsgView() || nullptr == pOsgNode->GetRealNode())
        return false;

    m_view = pView->GetOsgView();
    m_dispatch = std::make_shared<PickDispatch<CPointPick>>(this,
        [selector = m_pToolSelector](unsigned int id,unsigned int type)
        {
            return selector->CapturePickID(id,type);
        });
    m_pPicker = new osgEarth::Util::RTTPicker;
    m_pPicker->setCullMask(PICK_MASK);

    m_pPicker->setDefaultCallback(new RttPickerCallBack(m_dispatch));
    m_pPicker->addChild(pOsgNode->GetRealNode());
    m_pSceneGraph->SceneGraphRender()->AddUpdateOperation(
                new CModifyViewHandler(m_view.get(),m_pPicker.get(),true));

    return(true);
}

/// 释放工具
void CPointPick::ReleaseTool()
{
    // 先阻断回调，再将解绑交给渲染队列；操作自身持有视图和处理器。
    if(m_dispatch)
        m_dispatch->Invalidate();
    if(m_view.valid() && m_pPicker.valid())
    {
        m_pSceneGraph->SceneGraphRender()->AddUpdateOperation(
                    new CModifyViewHandler(m_view.get(),m_pPicker.get(),false));
    }
    m_pPicker = nullptr;
    m_view = nullptr;
    m_dispatch.reset();
}

void CPointPick::HitId(unsigned int unID,unsigned int type)
{
    m_pToolSelector->PickID(unID,type);
}

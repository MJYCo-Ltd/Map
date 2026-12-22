#include "IntersectionPick.h"
#include "PickDispatch.h"
#include <SceneGraph/ISceneGraph.h>
#include "../ToolSelector/ToolSelector.h"
#include <SceneGraph/IWindow.h>
#include <SceneGraph/IViewPort.h>
#include <Inner/IOsgViewPoint.h>
#include <Inner/OsgExtern/IOsgMapSceneNode.h>
#include <Inner/IRender.h>
#include <Inner/OsgExtern/OsgExtern.h>
#include <Plot/Map/IMap.h>
#include <osgEarth/Registry>
#include <osgEarth/ObjectIndex>
#include <osgUtil/LineSegmentIntersector>
class ObjectIntersectionHandle : public osgGA::GUIEventHandler
{
public:
    explicit ObjectIntersectionHandle(const std::shared_ptr<PickDispatch<IntersectionPick>>& dispatch):
        m_dispatch(dispatch)
    {

    }
    bool handle(const osgGA::GUIEventAdapter& ea, osgGA::GUIActionAdapter& aa)
    {
        unsigned m_unID =0;
        if (ea.getEventType() == osgGA::GUIEventAdapter::PUSH && ea.getButton() == osgGA::GUIEventAdapter::LEFT_MOUSE_BUTTON)
            m_EventType =1;
        else if (osgGA::GUIEventAdapter::DOUBLECLICK == ea.getEventType() && ea.getButtonMask() == osgGA::GUIEventAdapter::LEFT_MOUSE_BUTTON)
            m_EventType =2;
        else
            return false;
        osgViewer::View *view = dynamic_cast<osgViewer::View*>(aa.asView());
        if(nullptr == view)
            return false;

        osgUtil::LineSegmentIntersector::Intersections intersections;
        if (view->computeIntersections(ea.getX(), ea.getY(), intersections))
        {
         for (osgUtil::LineSegmentIntersector::Intersections::iterator hitr = intersections.begin(); hitr != intersections.end(); ++hitr)
         {
              const osg::NodePath& nodePath = hitr->nodePath;

              for(int i=0;i<nodePath.size();i++)
              {
                  osg::Node* node = nodePath.at(i);

                  osgEarth::Registry::instance()->getObjectIndex()->getObjectID(node,m_unID);
                  if(m_unID>0)
                      break ;
              }

         }
        }

         m_dispatch->Dispatch(m_unID, m_EventType);
        return false;
    }
protected:
    unsigned  int m_EventType = 0;      //1 单击 2双击
    std::shared_ptr<PickDispatch<IntersectionPick>> m_dispatch;
};

IntersectionPick::IntersectionPick(ISceneGraph *pSceneGraph, CToolSelector *pToolSelector):
IToolBase(pSceneGraph,pToolSelector){}

IntersectionPick::~IntersectionPick()
{
    ReleaseTool();
}

bool IntersectionPick::InitTool()
{
    if(mIntersectionHandle.valid())
        return true;
    if(nullptr == m_pSceneGraph || nullptr == m_pSceneGraph->GetMainWindow() ||
       nullptr == m_pSceneGraph->SceneGraphRender())
        return false;

    auto pView = dynamic_cast<IOsgViewPoint*>(m_pSceneGraph->GetMainWindow()->GetMainViewPoint());
    // 无地图或地图尚未加载时拒绝初始化，保留当前工具。
    if(nullptr == pView || nullptr == pView->GetOsgView() ||
       !ReadMapState(m_pSceneGraph->GetMap()).node.valid())
        return false;

    m_view = pView->GetOsgView();
    m_dispatch = std::make_shared<PickDispatch<IntersectionPick>>(this,
        [selector = m_pToolSelector](unsigned int id,unsigned int type)
        {
            return selector->CapturePickID(id,type);
        });
    mIntersectionHandle = new ObjectIntersectionHandle(m_dispatch);
    m_pSceneGraph->SceneGraphRender()->AddUpdateOperation(
        new CModifyViewHandler(m_view.get(), mIntersectionHandle.get(), true));
    return true;
}
void IntersectionPick::ReleaseTool()
{
    if(m_dispatch)
        m_dispatch->Invalidate();
    if(m_view.valid() && mIntersectionHandle.valid())
    {
        m_pSceneGraph->SceneGraphRender()->AddUpdateOperation(
            new CModifyViewHandler(m_view.get(), mIntersectionHandle.get(), false));
    }
    mIntersectionHandle = nullptr;
    m_view = nullptr;
    m_dispatch.reset();
}
void IntersectionPick::HitId(unsigned int unID,unsigned int type)
{
    m_pToolSelector->PickID(unID,type);
}

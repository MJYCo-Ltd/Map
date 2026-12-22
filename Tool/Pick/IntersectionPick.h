#ifndef INTERSECTIONPICK_H
#define INTERSECTIONPICK_H
#include <QObject>
#include <osgGA/GUIEventHandler>
#include <osgViewer/View>
#include <memory>
#include "PickTool.h"
class CToolSelector;
template<class Receiver> class PickDispatch;
class IntersectionPick: public QObject,public IToolBase
{
    Q_OBJECT
public:
    IntersectionPick(ISceneGraph *pSceneGraph, CToolSelector *pToolSelector);
    ~IntersectionPick() override;
    /**
     * @brief 初始化工具
     */
    bool InitTool();
    void ReleaseTool();
public slots:
    void HitId(unsigned int,unsigned int);

protected:
    osg::ref_ptr<osgGA::GUIEventHandler> mIntersectionHandle;
    osg::ref_ptr<osgViewer::View> m_view;
    std::shared_ptr<PickDispatch<IntersectionPick>> m_dispatch;
};

#endif // INTERSECTIONPICK_H

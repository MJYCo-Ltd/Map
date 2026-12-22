#ifndef CPOINTPICK_H
#define CPOINTPICK_H
#include <QObject>
#include <osgEarth/RTTPicker>
#include <osgViewer/View>
#include <memory>
#include "PickTool.h"

class CToolSelector;
template<class Receiver> class PickDispatch;
class CPointPick:public QObject,public IToolBase
{
    Q_OBJECT
public:
    CPointPick(ISceneGraph* pSceneGraph,CToolSelector*pToolSelector);
    ~CPointPick() override;

    /**
     * @brief 初始化工具
     */
    bool InitTool();
    void ReleaseTool();

public slots:
    void HitId(unsigned int,unsigned int);
protected:
    osg::ref_ptr<osgEarth::Util::RTTPicker> m_pPicker;
    osg::ref_ptr<osgViewer::View> m_view;
    std::shared_ptr<PickDispatch<CPointPick>> m_dispatch;
};

#endif // CPOINTPICK_H

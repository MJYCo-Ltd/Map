#ifndef CSCENELINE_H
#define CSCENELINE_H
#include <list>
#include <osgEarth/LineDrawable>
#include <Plot/SceneShape/ILine.h>
#include <Inner/ImplSceneGeometry.hpp>
class CSceneLine:public ImplSceneGeometry<ILine>
{
public:
    CONSTRUCTOR(CSceneLine,ImplSceneGeometry<ILine>)

protected:

    /**
     * @brief 线宽更改
     */
    void LineWidthChanged()
    {
        m_pendingLineChanges.width = true;
        ShapeChanged();
    }

    /**
     * @brief 线型更改
     */
    void LineTypeChanged()
    {
        m_pendingLineChanges.type = true;
        ShapeChanged();
    }

    /**
     * @brief 荧光状态更改
     */
    void GlowChanged()
    {
        m_pendingLineChanges.glow = true;
        ShapeChanged();
    }

    void CaptureFrameProperties() override
    {
        ImplSceneGeometry<ILine>::CaptureFrameProperties();
        m_frameLineChanges = std::exchange(m_pendingLineChanges,LineChanges{});
    }

    /**
     * @brief 构造模型
     */
    void CreateShape();

    /**
     * @brief 更新形状
     */
    void UpdateShape();
protected:
    osg::ref_ptr<osg::Vec3Array> m_pPreviousPoints;
    osg::ref_ptr<osg::Vec3Array> m_pNextPoints;
    struct LineChanges
    {
        bool width{false};
        bool type{false};
        bool glow{false};
    };
    LineChanges m_pendingLineChanges;
    LineChanges m_frameLineChanges;
};

#endif // CSCENELINE_H

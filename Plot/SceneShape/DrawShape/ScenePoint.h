#ifndef CSCENEPOINT_H
#define CSCENEPOINT_H
#include <Inner/ImplSceneGeometry.hpp>
#include <Plot/SceneShape/IPoint.h>
class CScenePoint:public ImplSceneGeometry<IPoint>
{
public:
    CONSTRUCTOR(CScenePoint,ImplSceneGeometry<IPoint>)

protected:
    /**
     * @brief 点大小更改
     */
    void PointSizeChanged() override
    {
        m_pendingPointChanges.size = true;
        ShapeChanged();
    }

    /**
     * @brief 图片路径更改
     */
    void ImagePathChanged() override
    {
        m_pendingPointChanges.image = true;
        ShapeChanged();
    }

    void CaptureFrameProperties() override
    {
        ImplSceneGeometry<IPoint>::CaptureFrameProperties();
        m_framePointChanges = std::exchange(m_pendingPointChanges,PointChanges{});
    }

    /**
     * @brief 更新形状
     */
    void UpdateShape() override;

    /**
     * @brief 构造模型
     */
    void CreateShape() override;
protected:
    struct PointChanges
    {
        bool size{false};
        bool image{false};
    };
    PointChanges m_pendingPointChanges;
    PointChanges m_framePointChanges;
};

#endif // CSCENEPOINT_H

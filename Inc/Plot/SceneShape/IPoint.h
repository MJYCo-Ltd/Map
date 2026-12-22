#ifndef INTERFACE_POINT_HEARDER_H
#define INTERFACE_POINT_HEARDER_H
#include <string>
#include <Plot/SceneShape/IGeometry.h>

/**
 * @brief 场景点节点
 */
class IPoint:public IGeometry
{
public:
    CONSTRUCTOR(IPoint,IGeometry)

    /**
     * @brief 设置点的大小
     */
    void SetPointSize(float fPointSize)
    {
        if(fPointSize > 0.f)
            SetShapeProperty(fPointSize,m_drawProperties.m_fPointSize,[this]{PointSizeChanged();});
    }
    float PointSize()const{return ReadShapeProperty(m_drawProperties.m_fPointSize);}

    /**
     * @brief 设置点显示的图片
     */
    void SetImage(const std::string& sImagePath)
    {
        SetShapeProperty(sImagePath,m_drawProperties.m_sImagePath,[this]{ImagePathChanged();});
    }
    std::string Image()const{return ReadShapeProperty(m_drawProperties.m_sImagePath);}
protected:
    virtual ~IPoint(){}

    /// 状态更改
    virtual void PointSizeChanged()=0;
    virtual void ImagePathChanged()=0;

protected:
    struct DrawProperties
    {
        float       m_fPointSize{1.f};
        std::string m_sImagePath;
    };
    DrawProperties m_drawProperties;
};

#endif//INTERFACE_POINT_HEARDER_H

#ifndef INTERFACE_POLYGON_3D_HEARDER_H
#define INTERFACE_POLYGON_3D_HEARDER_H

#include <Plot/SceneShape/IGeometry.h>

/**
 * @brief 多面体
 */
class IPolygon3D:public IGeometry
{
public:
    CONSTRUCTOR(IPolygon3D,IGeometry)

    /**
     * @brief 设置多边形的高度
     */
    void SetHeight(double dHeight)
    {
        if(dHeight > 0.)
            SetShapeProperty(dHeight,m_drawProperties.m_dHeight,[this]{HeightChanged();});
    }
    double Height(){return ReadShapeProperty(m_drawProperties.m_dHeight);}

    /**
     * @brief 设置是否显示底边
     */
    void ShowBottom(bool bShow)
    {
        SetShapeProperty(bShow,m_drawProperties.m_bShowBottom,[this]{ShapeChanged();});
    }
    bool IsBottomShow(){return ReadShapeProperty(m_drawProperties.m_bShowBottom);}
protected:
    virtual void HeightChanged()=0;
    virtual ~IPolygon3D(){}
protected:
    struct DrawProperties
    {
        double m_dHeight{1.}; /// 高度
        bool   m_bShowBottom{true};
    };
    DrawProperties m_drawProperties;
};

#endif//INTERFACE_POLYGON_3D_HEARDER_H

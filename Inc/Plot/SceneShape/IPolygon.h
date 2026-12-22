#ifndef INTERFACE_POLYGON_HEARDER_H
#define INTERFACE_POLYGON_HEARDER_H

#include <Plot/SceneShape/IGeometry.h>

/**
 * @brief 多边形节点
 * @attention 多边形的边不能自相交
 */
class IPolygon:public IGeometry
{
public:
    CONSTRUCTOR(IPolygon,IGeometry)

    /**
     * @brief 是否显示边界线
     */
    void ShowOutLine(bool bShowOutLine)
    {
        SetShapeProperty(bShowOutLine,m_drawProperties.m_bShowOutLine,[this]{DrawChanged();});
    }
    bool IsShowOutLine();

    /**
     * @brief 是否填充
     */
    void Fill(bool bFille)
    {
        SetShapeProperty(bFille,m_drawProperties.m_bFill,[this]{DrawChanged();});
    }
    bool IsFill(){return ReadShapeProperty(m_drawProperties.m_bFill);}
protected:
    virtual ~IPolygon(){}

    virtual void DrawChanged()=0;
protected:
    struct DrawProperties
    {
        bool m_bShowOutLine{false};
        bool m_bFill{true};
    };
    DrawProperties m_drawProperties;
};

#endif//INTERFACE_POLYGON_HEARDER_H

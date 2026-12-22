#ifndef INTERFACE_LINE_HEARDER_H
#define INTERFACE_LINE_HEARDER_H
#include <vector>
#include <Plot/SceneShape/IGeometry.h>
/**
 * @brief 绘制线
 */
class ILine:public IGeometry
{
public:
    enum LINE_TYPE
    {
        SOLID_LINE, /// 实线
        DOTTED_LINE /// 虚线
    };

    CONSTRUCTOR(ILine,IGeometry)

    /**
     * @brief 设置线宽度
     */
    virtual void SetLineWidth(unsigned int nWidth)
    {
        SetShapeProperty(nWidth,m_drawProperties.m_nLineWidth,[this]{LineWidthChanged();});
    }
    virtual unsigned int GetLineWidth(){return ReadShapeProperty(m_drawProperties.m_nLineWidth);}

    /**
     * @brief 设置线型
     */
    void SetLineType(LINE_TYPE lineType)
    {
        SetShapeProperty(lineType,m_drawProperties.m_emLineType,[this]{LineTypeChanged();});
    }
    LINE_TYPE GetLineType()const {return ReadShapeProperty(m_drawProperties.m_emLineType);}

    /**
     * @brief 是否开启荧光
     */
    void OpenGlow(bool bOpen)
    {
        SetShapeProperty(bOpen,m_drawProperties.m_bOpenGlow,[this]{GlowChanged();});
    }
    bool IsOpenGlow(){return ReadShapeProperty(m_drawProperties.m_bOpenGlow);}

protected:
    virtual void LineWidthChanged()=0;
    virtual void LineTypeChanged()=0;
    virtual void GlowChanged()=0;
    virtual ~ILine(){}
protected:
    struct DrawProperties
    {
        unsigned int m_nLineWidth{1u};
        LINE_TYPE    m_emLineType{SOLID_LINE};
        bool         m_bOpenGlow{false};
    };
    DrawProperties m_drawProperties;
};

#endif // INTERFACE_LINE_HEARDER_H

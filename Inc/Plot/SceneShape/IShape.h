#ifndef INTERFACE_SHAPE_HEARDER_H
#define INTERFACE_SHAPE_HEARDER_H
#include <mutex>
#include <utility>
#include <Plot/SceneShape/ICommonSceneNode.h>

/**
 * @brief 绘制模型的形状节点
 */
class IShape:public ICommonSceneNode
{
public:
    CONSTRUCTOR(IShape,ICommonSceneNode)

    /**
     * @brief 设置颜色
     */
    void SetColor(const SceneColor& rColor)
    {
        std::lock_guard<std::mutex> lock(m_propertyMutex);
        if(rColor != m_stColor)
        {
            m_stColor = rColor;
            ColorChanged();
        }
    }
    SceneColor Color() const{return ReadShapeProperty(m_stColor);}

protected:
    virtual ~IShape(){}
    /**
     * @brief 颜色更改消息
     */
    virtual void ColorChanged()=0;
    virtual void ShapeChanged()=0;

    template<typename V,typename Changed>
    void SetShapeProperty(const V& value,V& requested,Changed changed)
    {
        std::lock_guard<std::mutex> lock(m_propertyMutex);
        if(ShapePropertyDiffers(value,requested))
        {
            requested = value;
            changed();
        }
    }

    template<typename V>
    V ReadShapeProperty(const V& requested) const
    {
        std::lock_guard<std::mutex> lock(m_propertyMutex);
        return requested;
    }

    template<typename V>
    static bool ShapePropertyDiffers(const V& value,const V& requested)
    {
        return value != requested;
    }
    static bool ShapePropertyDiffers(double value,double requested)
    {
        return JUDGE_DOUBLE_DONT_EQUAL(value,requested);
    }
    static bool ShapePropertyDiffers(float value,float requested)
    {
        return JUDGE_FLOAT_DONT_EQUAL(value,requested);
    }

protected:
    // 无额外绘制参数的接口沿用空快照；具体接口声明自己的参数组。
    struct DrawProperties {};
    DrawProperties m_drawProperties;
    SceneColor m_stColor;
};

#endif//INTERFACE_SHAPE_HEARDER_H

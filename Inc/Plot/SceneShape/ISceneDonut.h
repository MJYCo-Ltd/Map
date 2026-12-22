#ifndef INTERFACE_SCENE_DONUT_HEARDER_H
#define INTERFACE_SCENE_DONUT_HEARDER_H
#include <Plot/SceneShape/ISensor.h>

/**
 * @brief 甜甜圈
 */
class ISceneDonut:public ISensor
{
public:
    CONSTRUCTOR(ISceneDonut,ISensor)
    /**
     * @brief 设内半径
     */
    void SetMinRadius(double dRadius)
    {
        SetShapeProperty(dRadius,m_drawProperties.m_dRMin,[this]{ShapeChanged();});
    }
	/**
     * @brief 设外半径
     */
    void SetMaxRadius(double dRadius)
    {
        SetShapeProperty(dRadius,m_drawProperties.m_dRMax,[this]{ShapeChanged();});
    }

protected:
    virtual ~ISceneDonut(){}
protected:
    struct DrawProperties
    {
        double m_dRMin{100000.0};
        double m_dRMax{5.};
    };
    DrawProperties m_drawProperties;
};

#endif

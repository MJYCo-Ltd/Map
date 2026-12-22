#ifndef INTERFACE_CONE_SENSOR_HEARDER_H
#define INTERFACE_CONE_SENSOR_HEARDER_H
#include <Plot/SceneShape/ISensor.h>

/**
 * @brief 圆锥传感器
 */
class IConeSensor:public ISensor
{
public:
    CONSTRUCTOR(IConeSensor,ISensor)

    /**
     * @brief 设置圆锥半角
     */
    void SetAngle(double dAngle)
    {
        SetShapeProperty(dAngle,m_drawProperties.m_dAngle,[this]{ShapeChanged();});
    }
    double Angle() const{return ReadShapeProperty(m_drawProperties.m_dAngle);}
protected:
    virtual ~IConeSensor(){}

protected:
    struct DrawProperties
    {
        double m_dAngle{5.0};
    };
    DrawProperties m_drawProperties;
};

#endif

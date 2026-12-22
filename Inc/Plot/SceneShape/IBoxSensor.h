#ifndef INTERFACE_BOX_SENSOR_HEARDER_H
#define INTERFACE_BOX_SENSOR_HEARDER_H
#include "ISensor.h"

/**
 * @brief 盒子传感器
 */
class IBoxSensor:public ISensor
{
public:
    CONSTRUCTOR(IBoxSensor,ISensor)

    /**
     * @brief 设置y/x轴的比率
     */
    void SetYXRadio(double dYXRatio)
    {
        if(dYXRatio > 0.)
            SetShapeProperty(dYXRatio,m_drawProperties.m_dYXRatio,[this]{ShapeChanged();});
    }
    double YXRadio() const{return ReadShapeProperty(m_drawProperties.m_dYXRatio);}

    /**
     * @brief 设置z/x轴的比率
     */
    void SetZXRadio(double dZXRatio)
    {
        if(dZXRatio > 0.)
            SetShapeProperty(dZXRatio,m_drawProperties.m_dZXRatio,[this]{ShapeChanged();});
    }
    double ZXRadio() const{return ReadShapeProperty(m_drawProperties.m_dZXRatio);}
protected:
    virtual ~IBoxSensor(){}

protected:
    struct DrawProperties
    {
        double m_dYXRatio{1.};
        double m_dZXRatio{1.};
    };
    DrawProperties m_drawProperties;
};

#endif

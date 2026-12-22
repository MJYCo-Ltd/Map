#ifndef INTERFACE_SCONE_SENSOR_HEARDER_H
#define INTERFACE_SCONE_SENSOR_HEARDER_H
#include <Plot/SceneShape/ISensor.h>

/**
 * @brief 方锥传感器
 */
class ISConeSensor:public ISensor
{
public:
    ISConeSensor(ISceneGraph* pSceneGraph):ISensor(pSceneGraph){}
    /**
     * @brief 设置运动垂向半角
     */
    void SetHAngle(double dHAngle)
    {
        SetShapeProperty(dHAngle,m_drawProperties.m_dHAngle,[this]{ShapeChanged();});
    }
    double HAngle() const {return ReadShapeProperty(m_drawProperties.m_dHAngle);}

    /**
     * @brief 设置运动方向上半角
     */
    void SetVAngle(double dVAngle)
    {
        SetShapeProperty(dVAngle,m_drawProperties.m_dVAngle,[this]{ShapeChanged();});
    }
    double VAngle()const{return ReadShapeProperty(m_drawProperties.m_dVAngle);}
protected:
    virtual ~ISConeSensor(){}
protected:
    struct DrawProperties
    {
        double m_dHAngle{5.};
        double m_dVAngle{5.};
    };
    DrawProperties m_drawProperties;
};

#endif

#ifndef INTERFACE_SENSOR_HEARDER_H
#define INTERFACE_SENSOR_HEARDER_H
#include <Plot/SceneShape/IShape.h>

/**
 * @brief 传感器基类
 */
class ISensor:public IShape
{
public:
    enum EffectType
    {
        UNIFORM_MOTION,//匀速运动
        NO_EFFECTE     //没有特效
    };
    CONSTRUCTOR(ISensor,IShape)

    /**
     * @brief 是否显示背面
     * @param bShow
     */
    void SetShowBack(bool bShow)
    {
        SetShapeProperty(bShow,m_sensorProperties.m_bShowBack,[this]{ShowBackChanged();});
    }
    bool ShowBack()const{return ReadShapeProperty(m_sensorProperties.m_bShowBack);}

    /**
     * @brief 显示面
     */
    void ShowFace(bool bShow)
    {
        SetShapeProperty(bShow,m_sensorProperties.m_bShowFace,[this]{ShowTypeChanged();});
    }
    bool IsShowFace()const{return ReadShapeProperty(m_sensorProperties.m_bShowFace);}

    /**
     * @brief 显示线
     */
    void ShowLine(bool bShow)
    {
        SetShapeProperty(bShow,m_sensorProperties.m_bShowLine,[this]{ShowTypeChanged();});
    }
    bool IsShowLine()const{return ReadShapeProperty(m_sensorProperties.m_bShowLine);}

    /**
     * @brief 设置距离
     */
    void SetDistance(double dDistance)
    {
        SetShapeProperty(dDistance,m_sensorProperties.m_dDistance,[this]{DistanceChanged();});
    }
    double Distance()const{return ReadShapeProperty(m_sensorProperties.m_dDistance);}

    /**
     * @brief 设置特效模式
     */
    void SetEffects(EffectType type)
    {
        SetShapeProperty(type,m_sensorProperties.m_emEffect,[this]{EffectsChanged();});
    }
    const EffectType Effects()const{return ReadShapeProperty(m_sensorProperties.m_emEffect);}

    /**
     * @brief 设置波的个数模式
     */
    void SetCount(unsigned short unCount)
    {
        if(unCount == 0)
        {
            return;
        }
        SetShapeProperty(unCount,m_sensorProperties.m_unCount,[this]{CountChanged();});
    }
    unsigned short Count()const{return ReadShapeProperty(m_sensorProperties.m_unCount);}

    /**
     * @brief 设置波束的方向是不是向外走
     */
    void SetOut(bool bOut)
    {
        SetShapeProperty(bOut,m_sensorProperties.m_bOut,[this]{DirectionChanged();});
    }
    bool IsOut()const{return ReadShapeProperty(m_sensorProperties.m_bOut);}

    /**
     * @brief 设置波束的频率
     */
    void SetFreq(unsigned short unFreq)
    {
        if(unFreq == 0)
        {
            return;
        }
        SetShapeProperty(unFreq,m_sensorProperties.m_unFreq,[this]{FreqChanged();});
    }
    unsigned short Freq()const{return ReadShapeProperty(m_sensorProperties.m_unFreq);}

protected:
    virtual ~ISensor(){}

    virtual void DistanceChanged()=0;
    virtual void ShowTypeChanged()=0;
    virtual void EffectsChanged()=0;
    virtual void CountChanged()=0;
    virtual void DirectionChanged()=0;
    virtual void FreqChanged()=0;
    virtual void ShowBackChanged()=0;
protected:
    struct SensorProperties
    {
        bool       m_bShowLine{true};
        bool       m_bShowFace{true};
        bool       m_bShowBack{true};
        double     m_dDistance{1.};
        unsigned short m_unCount{10u};
        unsigned short m_unFreq{1u};
        bool       m_bOut{true};
        EffectType m_emEffect{NO_EFFECTE};
    };
    SensorProperties m_sensorProperties;
};

#endif

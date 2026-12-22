#ifndef INTERFACE_ELLIPSOID_SENSOR_HEARDER_H
#define INTERFACE_ELLIPSOID_SENSOR_HEARDER_H
#include <string>
#include <Plot/SceneShape/ISensor.h>

/**
 * @brief 场景图片类
 */
class IEllipsoidSensor:public ISensor
{
public:
    enum DRAW_TYPE
    {
        FULL_PART, /// 整个椭球
        SUB_PART,  /// 一部分椭球
        SCONE_PART,/// 椭球的方锥部分
        CONE_PART  /// 椭球的圆锥部分
    };
    CONSTRUCTOR(IEllipsoidSensor,ISensor)

    /**
     * @brief 设置赤道半径 [m]
     */
    void SetEquator(double dEquator)
    {
        if(dEquator > 0.)
            SetShapeProperty(dEquator,m_drawProperties.m_dEquator,[this]{ShapeChanged();});
    }
    double Equator()const{return ReadShapeProperty(m_drawProperties.m_dEquator);}

    /**
     * @brief 设置极半径 [m]
     */
    void SetPolar(double dPolar)
    {
        if(dPolar > 0.)
            SetShapeProperty(dPolar,m_drawProperties.m_dPolar,[this]{ShapeChanged();});
    }
    double Polar()const{return ReadShapeProperty(m_drawProperties.m_dPolar);}

    /**
     * @brief 设置椭球的纹理
     */
    void SetImage(const std::string& sImage)
    {
        SetShapeProperty(sImage,m_drawProperties.m_sImagePath,[this]{ShapeChanged();});
    }
    std::string Image()const{return ReadShapeProperty(m_drawProperties.m_sImagePath);}

    /**
     * @brief 设置绘制类型
     */
    void SetDrawType(DRAW_TYPE type)
    {
        SetShapeProperty(type,m_drawProperties.m_emDrawType,[this]{ShapeChanged();});
    }
    DRAW_TYPE DrawType()const{return ReadShapeProperty(m_drawProperties.m_emDrawType);}

    /**
     * @brief 设置水平探测范围[deg][-180,180]
     */
    void SetAzimuth(double dMin,double dMax)
    {
        std::lock_guard<std::mutex> lock(m_propertyMutex);
        if((dMax-dMin)>0
                && dMin>=-180
                && dMax<=180
                && (fabs(dMin-m_drawProperties.m_dMinAzim)>DBL_EPSILON ||
                    fabs(dMax-m_drawProperties.m_dMaxAzim)>DBL_EPSILON))
        {
            m_drawProperties.m_dMinAzim=dMin;
            m_drawProperties.m_dMaxAzim=dMax;
            ShapeChanged();
        }
    }
    double MinAzimuth()const{return ReadShapeProperty(m_drawProperties.m_dMinAzim);}
    double MaxAzimuth()const{return ReadShapeProperty(m_drawProperties.m_dMaxAzim);}

    /**
     * @brief 设置垂直探测范围 [deg][-90,90]
     */
    void SetElevation(double dMin,double dMax)
    {
        std::lock_guard<std::mutex> lock(m_propertyMutex);
        if((dMax-dMin)>0
                && dMin>=-90
                && dMax<=90
                && (fabs(dMin-m_drawProperties.m_dMinElev)>DBL_EPSILON ||
                    fabs(dMax-m_drawProperties.m_dMaxElev)>DBL_EPSILON))
        {
            m_drawProperties.m_dMinElev=dMin;
            m_drawProperties.m_dMaxElev=dMax;
            ShapeChanged();
        }
    }
    double MinElevation()const{return ReadShapeProperty(m_drawProperties.m_dMinElev);}
    double MaxElevation()const{return ReadShapeProperty(m_drawProperties.m_dMaxElev);}

    /**
     * @brief 设置圆锥半角[deg][0~90]
     */
    void SetConeAngle(double dAngle)
    {
        if(dAngle > 0.)
            SetShapeProperty(dAngle,m_drawProperties.m_dAngle,[this]{ShapeChanged();});
    }
    double ConeAngle()const{return ReadShapeProperty(m_drawProperties.m_dAngle);}

    /**
     * @brief 设置方锥半角[deg][0~90]
     */
    void SetSConeHAngle(double dHAngle)
    {
        if(dHAngle > 0.)
            SetShapeProperty(dHAngle,m_drawProperties.m_dHAngle,[this]{ShapeChanged();});
    }
    double SConeHAngle()const{return ReadShapeProperty(m_drawProperties.m_dHAngle);}

    /**
     * @brief 设置方锥半角[deg][0~90]
     */
    void SetSConeVAngle(double dVAngle)
    {
        if(dVAngle > 0.)
            SetShapeProperty(dVAngle,m_drawProperties.m_dVAngle,[this]{ShapeChanged();});
    }
    double SConeVAngle()const{return ReadShapeProperty(m_drawProperties.m_dVAngle);}

    /**
     * @brief 设置椭球纬度上划分的个数
     * @attention 经度上为纬度上划分的个数的2倍
     */
    void SetLatSegMents(unsigned int nSgements)
    {
        SetShapeProperty(nSgements,m_drawProperties.m_unSegments,[this]{ShapeChanged();});
    }
    unsigned int LatSegmentsconst()const{return ReadShapeProperty(m_drawProperties.m_unSegments);}

protected:
    virtual ~IEllipsoidSensor(){}
protected:
    struct DrawProperties
    {
        DRAW_TYPE m_emDrawType{FULL_PART};
        unsigned int m_unSegments{18u};
        double m_dEquator{1.}; /// 赤道半径
        double m_dPolar{1.};   /// 极半径
        double m_dMinAzim{-1.};
        double m_dMaxAzim{1.};
        double m_dMinElev{-1.0};
        double m_dMaxElev{1.};
        double m_dHAngle{1.};
        double m_dVAngle{1.};
        double m_dAngle{1.};
        std::string m_sImagePath;
    };
    DrawProperties m_drawProperties;
};

#endif//INTERFACE_ELLIPSOID_SENSOR_HEARDER_H

#ifndef INTERFACE_SCENE_ATTITUDE_GROUP_HEARDER_H
#define INTERFACE_SCENE_ATTITUDE_GROUP_HEARDER_H
#include <VersionMathCommon.h>
#include <Math/Matrix.h>
#include <Math/YPRAngle.h>
#include <SceneGraph/ISceneGroup.h>

/**
 * @brief 场景节点类
 */
class ISceneAttitudeGroup:public ISceneGroup
{
public:
    CONSTRUCTOR(ISceneAttitudeGroup,ISceneGroup)

    ISceneAttitudeGroup* AsSceneAttitudeGroup(){return(this);}

    /**
     * @brief 设置场景节点的位置
     */
    void SetPos(const ScenePos& rPos){std::lock_guard<std::mutex> lock(m_propertyMutex);JUDGE_EQUAL_CALL_FUNCTION(rPos,m_stPos,PosChanged)}
    ScenePos GetPos() const{std::lock_guard<std::mutex> lock(m_propertyMutex);return(m_stPos);}

    /**
     * @brief 设置姿态
     */
    void SetAttitude(const SceneAttitude& rAttitude)
    {
        std::lock_guard<std::mutex> lock(m_propertyMutex);
        if(rAttitude != m_stAttitude)
        {
            Math::YPRROTATE type=Math::YPR;
            switch(rAttitude.rotaOrder)
            {
            case SR_RPY:
            case SR_XYZ:
                type=Math::RPY;
                break;
            case SR_RYP:
            case SR_XZY:
                type=Math::RYP;
                break;
            case SR_PRY:
            case SR_YXZ:
                type=Math::PRY;
                break;
            case SR_PYR:
            case SR_YZX:
                type=Math::PYR;
                break;
            case SR_YRP:
            case SR_ZXY:
                type=Math::YRP;
                break;
            default:
                break;
            }
            m_stAttitude=rAttitude;
            m_matAttitude=Math::CYPRAngle::CreateMatrix(rAttitude.dRoll*DD2R,
                                                       rAttitude.dPitch*DD2R,
                                                       rAttitude.dYaw*DD2R,type);
            AttitudeChanged();
        }
    }
    void SetAttitude(const Math::CMatrix& rMatrix){std::lock_guard<std::mutex> lock(m_propertyMutex);JUDGE_EQUAL_CALL_FUNCTION(rMatrix,m_matAttitude,AttitudeMatrixChanged)}
    Math::CMatrix Attitude()const{std::lock_guard<std::mutex> lock(m_propertyMutex);return(m_matAttitude);}

    /**
     * @brief 设置旋转依赖的中心点
     * @attention 例如人的手是相对于肘关节进行
                  旋转，而不是手腕
     */
    void SetPivotPos(const ScenePos& rPivotPos){std::lock_guard<std::mutex> lock(m_propertyMutex);JUDGE_EQUAL_CALL_FUNCTION(rPivotPos,m_stPivot,PivotPosChanged)}
    ScenePos PivotPos() const{std::lock_guard<std::mutex> lock(m_propertyMutex);return(m_stPivot);}
protected:
    virtual ~ISceneAttitudeGroup(){}

    virtual void PosChanged()=0;
    virtual void AttitudeChanged()=0;
    virtual void AttitudeMatrixChanged()=0;
    virtual void PivotPosChanged()=0;
protected:
    Math::CMatrix m_matAttitude;
    ScenePos      m_stPos;
    ScenePos      m_stPivot;
    SceneAttitude m_stAttitude;
};

#endif // INTERFACE_SCENE_ATTITUDE_GROUP_HEARDER_H

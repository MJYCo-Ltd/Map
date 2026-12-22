#ifndef IMPL_SCENE_ATTITUDE_GROUP_H
#define IMPL_SCENE_ATTITUDE_GROUP_H
#include <VersionMathCommon.h>
#include <Inner/OsgExtern/MyPositionAttitudeTransform.h>
#include <Math/YPRAngle.h>
#include <Inner/Common/ImplSceneGroup.hpp>

/**
 *  实现ISceneAttitudeGroup的接口
 */
template <typename T>
class ImplSceneAttitudeGroup:public ImplSceneGroup<T>
{
public:
    CONSTRUCTOR(ImplSceneAttitudeGroup,ImplSceneGroup<T>)

protected:
    void CaptureFrameProperties() override
    {
        ImplSceneGroup<T>::CaptureFrameProperties();
        m_bFramePosChanged=std::exchange(m_bPosChanged,false);
        m_bFrameAttitudeChanged=std::exchange(m_bAttitudeChanged,false);
        m_bFrameAttitudeMatrixChanged=std::exchange(m_bAttitudeMatrixChanged,false);
        m_bFramePivotChanged=std::exchange(m_bPivotChanged,false);
        if(m_bFramePosChanged)
        {
            m_framePos=T::m_stPos;
        }
        if(m_bFrameAttitudeChanged || m_bFrameAttitudeMatrixChanged)
        {
            m_frameAttitude=T::m_matAttitude;
        }
        if(m_bFramePivotChanged)
        {
            m_framePivot=T::m_stPivot;
        }
    }

    void UpdateNodeFrame() override
    {
        if(m_bFramePosChanged)
        {
            m_pOsgAttitudeNode->setPosition(osg::Vec3d(m_framePos.dX,m_framePos.dY,m_framePos.dZ));
        }

        if(m_bFrameAttitudeChanged || m_bFrameAttitudeMatrixChanged)
        {
            m_pOsgAttitudeNode->SetRotateMatrix(m_frameAttitude);
        }

        if(m_bFramePivotChanged)
        {
            m_pOsgAttitudeNode->setPivotPoint(osg::Vec3(m_framePivot.dX,m_framePivot.dY,m_framePivot.dZ));
        }

    }

    /**
     * @brief 重写节点初始化
     */
    void InitNode()
    {
        ImplCommonSceneNode<T>::InitNode();
        m_pOsgAttitudeNode = new CMyPositionAttitudeTransform;
        ImplSceneGroup<T>::SetGroupNode(m_pOsgAttitudeNode.get());
    }

    /// 状态更改
    void PosChanged()SET_TRUE_NODE_UPDATE(m_bPosChanged)
    void AttitudeChanged()SET_TRUE_NODE_UPDATE(m_bAttitudeChanged)
    void AttitudeMatrixChanged()SET_TRUE_NODE_UPDATE(m_bAttitudeMatrixChanged)
    void PivotPosChanged()SET_TRUE_NODE_UPDATE(m_bPivotChanged)
protected:
    bool m_bPosChanged{false};
    bool m_bAttitudeChanged{false};
    bool m_bAttitudeMatrixChanged{false};
    bool m_bPivotChanged{false};
    bool m_bFramePosChanged{false};
    bool m_bFrameAttitudeChanged{false};
    bool m_bFrameAttitudeMatrixChanged{false};
    bool m_bFramePivotChanged{false};
    ScenePos m_framePos;
    ScenePos m_framePivot;
    Math::CMatrix m_frameAttitude;
    osg::observer_ptr<CMyPositionAttitudeTransform>   m_pOsgAttitudeNode; /// 本节点
};

#endif // IMPL_SCENE_ATTITUDE_GROUP_H

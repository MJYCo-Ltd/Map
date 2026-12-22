#ifndef IMPL_SCENE_SENSOR_H
#define IMPL_SCENE_SENSOR_H
#include <osg/PolygonMode>
#include <osg/MatrixTransform>
#include <osg/Timer>
#include <osg/Uniform>
#include <Inner/ImplSceneShape.hpp>

/**
 *  实现ISceneSensor所有的接口
 */
template <typename T>
class ImplSceneSensor:public ImplSceneShape<T>
{
public:
    CONSTRUCTOR(ImplSceneSensor,ImplSceneShape<T>)

protected:
    void CaptureFrameProperties() override
    {
        ImplSceneShape<T>::CaptureFrameProperties();
        m_frameSensorProperties = T::m_sensorProperties;
        m_frameDistanceChanged = std::exchange(m_bDistanceChanged,false);
        m_frameShowTypeChanged = std::exchange(m_bShowTypeChanged,false);
        m_frameEffectChanged = std::exchange(m_bEffectChanged,false);
        m_frameShowBackChanged = std::exchange(m_bShowBackChanged,false);
        m_framePulseParametersChanged = std::exchange(m_bPulseParametersChanged,false);
    }

    bool HasFrameUniforms() const override
    {
        return ImplSceneShape<T>::HasFrameUniforms() || m_framePulseEnabled;
    }

    void ApplyFrameUniforms(osg::StateSet& state) override
    {
        ImplSceneShape<T>::ApplyFrameUniforms(state);
        if(m_framePulseEnabled)
        {
            state.addUniform(new osg::Uniform("fPulseStartTime",m_fPulseStartTime));
            state.addUniform(new osg::Uniform(
                                 "fPulseStep",1.f / m_frameSensorProperties.m_unCount));
            state.addUniform(new osg::Uniform(
                                 "fPulseIntervalTime",1.f / m_frameSensorProperties.m_unFreq));
            state.addUniform(new osg::Uniform("bIsOut",m_frameSensorProperties.m_bOut));
        }
    }

    /**
    * @brief 显示类型修改
    */
    void ShowTypeChanged()SET_TRUE_NODE_UPDATE(m_bShowTypeChanged)
    void DistanceChanged()SET_TRUE_NODE_UPDATE(m_bDistanceChanged)
    void EffectsChanged()SET_TRUE_NODE_UPDATE(m_bEffectChanged)
    void ShowBackChanged()SET_TRUE_NODE_UPDATE(m_bShowBackChanged)
    void CountChanged()SET_TRUE_NODE_UPDATE(m_bPulseParametersChanged)
    void DirectionChanged()SET_TRUE_NODE_UPDATE(m_bPulseParametersChanged)
    void FreqChanged()SET_TRUE_NODE_UPDATE(m_bPulseParametersChanged)

    void UpdateFaceState()
    {
        m_pFaceGroup->setStateSet(
            ImplSceneShape<T>::m_pSceneGraph->ResouceLoader()->GetOrCreateStateSet(
                FACE_STATE | (m_frameSensorProperties.m_bShowBack ? 0u : unsigned(CULL_BACK))));
    }

    void UpdateSensorFrame() override
    {
        if(m_frameDistanceChanged)
        {
            const double distance = m_frameSensorProperties.m_dDistance;
            m_pScalTransform->setMatrix(osg::Matrix::scale(distance,distance,distance));
        }

        if(m_frameShowTypeChanged)
        {
            if(m_frameSensorProperties.m_bShowLine)
            {
                m_pLineGroup->setNodeMask(0xffffffffu);
            }
            else
            {
                m_pLineGroup->setNodeMask(0);
            }

            if(m_frameSensorProperties.m_bShowFace)
            {
                m_pFaceGroup->setNodeMask(0xffffffffu);
            }
            else
            {
                m_pFaceGroup->setNodeMask(0);
            }
        }

        if(m_frameShowBackChanged)
        {
            UpdateFaceState();
        }

        if(m_frameEffectChanged)
        {
            const bool pulseEnabled = m_frameSensorProperties.m_emEffect == T::UNIFORM_MOTION;
            if(pulseEnabled != m_framePulseEnabled)
            {
                m_framePulseEnabled = pulseEnabled;
                if(pulseEnabled)
                {
                    m_fPulseStartTime = static_cast<float>(osg::Timer::instance()->time_s());
                }
                this->m_bStateChanged = true;
            }
            ImplSceneShape<T>::SetFrameState(PULSE_DRAW_STATE,pulseEnabled);
        }
        if(m_framePulseEnabled && m_framePulseParametersChanged)
        {
            this->m_bStateChanged = true;
        }
    }

    /// 重写初始化状态
    void InitNode()
    {
        {
            std::lock_guard<std::mutex> lock(this->m_propertyMutex);
            m_frameSensorProperties = T::m_sensorProperties;
        }
        ImplSceneShape<T>::InitNode();

        m_pLineGroup = new osg::Group;
        m_pFaceGroup = new osg::Group;
        m_pScalTransform = new osg::MatrixTransform;

        const double distance = m_frameSensorProperties.m_dDistance;
        m_pScalTransform->setMatrix(osg::Matrix::scale(distance,distance,distance));
        m_pScalTransform->addChild(m_pLineGroup.get());
        m_pScalTransform->addChild(m_pFaceGroup.get());

        m_pLineGroup->addChild(ImplSceneShape<T>::m_pGeometry.get());
        m_pFaceGroup->addChild(ImplSceneShape<T>::m_pGeometry.get());

        /// 线模型只绘制线 面模型只绘制面
        m_pLineGroup->setStateSet(ImplSceneShape<T>::m_pSceneGraph->ResouceLoader()->GetOrCreateStateSet(LINE_STATE));
        UpdateFaceState();

        m_pScalTransform->setNodeMask(ImplSceneShape<T>::m_preMask);
        ImplSceneShape<T>::m_pGeometry->setNodeMask(~0u);
        ImplSceneShape<T>::SetOsgNode(m_pScalTransform.get());
    }
protected:
    osg::observer_ptr<osg::Group>    m_pFaceGroup;
    osg::observer_ptr<osg::Group>    m_pLineGroup;
    osg::observer_ptr<osg::MatrixTransform> m_pScalTransform;
    bool       m_bDistanceChanged{false};
    bool       m_bShowTypeChanged{false};
    bool       m_bEffectChanged{false};
    bool       m_bShowBackChanged{false};
    bool       m_bPulseParametersChanged{false};
    bool       m_frameDistanceChanged{false};
    bool       m_frameShowTypeChanged{false};
    bool       m_frameEffectChanged{false};
    bool       m_frameShowBackChanged{false};
    bool       m_framePulseParametersChanged{false};
    bool       m_framePulseEnabled{false};
    float      m_fPulseStartTime{0.f};
    typename T::SensorProperties m_frameSensorProperties;
};

#endif // IMPL_SCENE_SENSOR_H

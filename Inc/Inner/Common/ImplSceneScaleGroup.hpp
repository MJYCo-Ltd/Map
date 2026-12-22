#ifndef IMPL_SCENE_SCALE_GROUP_H
#define IMPL_SCENE_SCALE_GROUP_H

#include <osg/AutoTransform>
#include <Inner/Common/ImplSceneGroup.hpp>

/**
 *  实现ISceneScaleGroup所有的接口
 */
template <typename T>
class ImplSceneScaleGroup:public ImplSceneGroup<T>
{
public:
    CONSTRUCTOR(ImplSceneScaleGroup,ImplSceneGroup<T>)

protected:
    void InitNode()
    {
        ImplCommonSceneNode<T>::InitNode();
        {
            std::lock_guard<std::mutex> lock(this->m_propertyMutex);
            m_frameAutoScal=T::m_bAutoScal;
            m_frameMinScal=T::m_dMinScal;
            m_frameMaxScal=T::m_dMaxScal;
            m_frameScal=T::m_dScalBit;
        }
        m_pAutoScaleTransform = new osg::AutoTransform;
        m_pAutoScaleTransform->setAutoScaleToScreen(m_frameAutoScal);
        m_pAutoScaleTransform->setMinimumScale(m_frameMinScal);
        m_pAutoScaleTransform->setMaximumScale(m_frameMaxScal);
        m_pAutoScaleTransform->setScale(m_frameScal);

        ImplSceneGroup<T>::SetGroupNode(m_pAutoScaleTransform.get());
    }

    /**
     * @brief 位置更改
     */
    void ScalChanged()SET_TRUE_NODE_UPDATE(m_bScaleChanged)
    void AutoScalChanged()SET_TRUE_NODE_UPDATE(m_bAutoScalChanged)
    void MinScalChanged()SET_TRUE_NODE_UPDATE(m_bMinScalChanged)
    void MaxScalChanged()SET_TRUE_NODE_UPDATE(m_bMaxScalChanged)

    void CaptureFrameProperties() override
    {
        ImplSceneGroup<T>::CaptureFrameProperties();
        m_bFrameScaleChanged=std::exchange(m_bScaleChanged,false);
        m_bFrameAutoScalChanged=std::exchange(m_bAutoScalChanged,false);
        m_bFrameMinScalChanged=std::exchange(m_bMinScalChanged,false);
        m_bFrameMaxScalChanged=std::exchange(m_bMaxScalChanged,false);
        m_frameAutoScal=T::m_bAutoScal;
        m_frameMinScal=T::m_dMinScal;
        m_frameMaxScal=T::m_dMaxScal;
        m_frameScal=T::m_dScalBit;
    }

    void UpdateNodeFrame() override
    {
        if(m_bFrameScaleChanged)
        {
            if(!m_frameAutoScal)
            {
                m_pAutoScaleTransform->setScale(m_frameScal);
            }
        }

        if(m_bFrameAutoScalChanged)
        {
            if(!m_frameAutoScal)
            {
                m_pAutoScaleTransform->setScale(m_frameScal);
            }
            m_pAutoScaleTransform->setAutoScaleToScreen(m_frameAutoScal);
        }

        if(m_bFrameMinScalChanged)
        {
            m_pAutoScaleTransform->setMinimumScale(m_frameMinScal);
        }

        if(m_bFrameMaxScalChanged)
        {
            m_pAutoScaleTransform->setMaximumScale(m_frameMaxScal);
        }

    }

protected:
    osg::observer_ptr<osg::AutoTransform> m_pAutoScaleTransform;
    bool m_bScaleChanged{false};
    bool m_bAutoScalChanged{false};
    bool m_bMinScalChanged{false};
    bool m_bMaxScalChanged{false};
    bool m_bFrameScaleChanged{false};
    bool m_bFrameAutoScalChanged{false};
    bool m_bFrameMinScalChanged{false};
    bool m_bFrameMaxScalChanged{false};
    bool m_frameAutoScal{false};
    double m_frameScal{1.};
    double m_frameMinScal{};
    double m_frameMaxScal{DBL_MAX};
};

#endif // IMPL_SCENE_MODEL_H

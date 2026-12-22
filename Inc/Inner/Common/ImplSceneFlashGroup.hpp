#ifndef IMPL_SCENE_FLASH_GROUP_H
#define IMPL_SCENE_FLASH_GROUP_H

#include <osg/Timer>
#include <osgEarth/VirtualProgram>
#include <osgEarth/Shaders>

#include <Inner/Common/ImplSceneGroup.hpp>
#include <SceneGraph/ISceneGroup.h>
#include <Inner/ILoadResource.h>

/**
 *  实现ISceneFlashGroup的接口
 */
template <typename T>
class ImplSceneFlashGroup:public ImplSceneGroup<T>
{
public:
    CONSTRUCTOR(ImplSceneFlashGroup,ImplSceneGroup<T>)

protected:

    /**
     * @brief 初始化场景节点
     */
    void InitNode()
    {
        m_frameFlash=T::m_bFlash;
        m_frameColor=T::m_stFlahColor;
        m_frameHZ=T::m_fFlashHZ;
        m_flashStartTime=static_cast<float>(osg::Timer::instance()->time_s());
        if(m_frameFlash)
            this->m_frameAbilityState |= FLASH_DRAW_STATE;
        ImplSceneGroup<T>::InitNode();
    }

    void FlashStatusChanged()SET_TRUE_NODE_UPDATE(m_bStatusChanged)
    void FlashColorChanged()SET_TRUE_NODE_UPDATE(m_bColorChanged)
    void FlashFlashChanged()SET_TRUE_NODE_UPDATE(m_bFlashChanged)

    void CaptureFrameProperties() override
    {
        ImplSceneGroup<T>::CaptureFrameProperties();
        m_bFrameStatusChanged=std::exchange(m_bStatusChanged,false);
        m_bFrameColorChanged=std::exchange(m_bColorChanged,false);
        m_bFrameFlashChanged=std::exchange(m_bFlashChanged,false);
        m_frameFlash=T::m_bFlash;
        m_frameColor=T::m_stFlahColor;
        m_frameHZ=T::m_fFlashHZ;
    }

    unsigned StateSet() override
    {
        const unsigned state=ImplSceneGroup<T>::StateSet();
        std::lock_guard<std::mutex> lock(T::m_propertyMutex);
        return state | (T::m_bFlash ? unsigned(FLASH_DRAW_STATE) : 0u);
    }

    void UpdateNodeFrame() override
    {
        ImplSceneGroup<T>::UpdateNodeFrame();
        // 组开关独立于手工位和节点自身能力；不能通过清除手工位实现关闭。
        unsigned bits=m_frameFlash ? unsigned(FLASH_DRAW_STATE) : 0u;
        for(const auto& ability : this->m_frameAbilities)
            if(ability.state) bits |= ability.state->stateBits;
        if(bits != this->m_frameAbilityState || m_bFrameFlashChanged ||
                (m_frameFlash && (m_bFrameColorChanged || m_bFrameStatusChanged)))
            this->m_bStateChanged=true;
        this->m_frameAbilityState=bits;
        if(m_bFrameStatusChanged)
            m_flashStartTime=static_cast<float>(osg::Timer::instance()->time_s());
    }

    bool HasFrameUniforms() const override
    {
        return m_frameFlash || ImplSceneGroup<T>::HasFrameUniforms();
    }

    void ApplyFrameUniforms(osg::StateSet& state) override
    {
        if(m_frameFlash)
        {
            state.addUniform(new osg::Uniform("flashStartTime",m_flashStartTime));
            state.addUniform(new osg::Uniform("flashIntervalTime",1.f/m_frameHZ));
            state.addUniform(new osg::Uniform("flashDurTime",0.5f/m_frameHZ));
            state.addUniform(new osg::Uniform("flashColor",osg::Vec4(
                m_frameColor.fR,m_frameColor.fG,m_frameColor.fB,m_frameColor.fA)));
        }
        // 同一组节点上的显式能力优先，子节点也可用自己的能力覆盖组效果。
        ImplSceneGroup<T>::ApplyFrameUniforms(state);
    }
protected:
    bool m_bStatusChanged{false};
    bool m_bColorChanged{false};
    bool m_bFlashChanged{false};
    bool m_bFrameStatusChanged{false};
    bool m_bFrameColorChanged{false};
    bool m_bFrameFlashChanged{false};
    bool m_frameFlash{true};
    SceneColor m_frameColor;
    float m_frameHZ{1.f};
    float m_flashStartTime{};
};

#endif // IMPL_SCENE_FLASH_GROUP_H

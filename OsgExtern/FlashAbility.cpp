#include <SceneGraph/ISceneGraph.h>
#include <Inner/ILoadResource.h>
#include <osg/Timer>
#include "FlashAbility.h"

void CFlashAbility::InitAbility()
{
    SetFlash(true);
}

void CFlashAbility::RemoveAbility()
{
    SetFlash(false);
}

void CFlashAbility::UpdateAbility()
{
    ImplNodeAbility<IFlashAbility>::UpdateAbility();
}

unsigned CFlashAbility::StateBits() const
{
    std::lock_guard<std::mutex> lock(m_abilityMutex);
    return m_bFlash ? unsigned(FLASH_DRAW_STATE) : 0u;
}

std::shared_ptr<const INodeAbility::FrameState> CFlashAbility::CaptureFrame()
{
    std::lock_guard<std::mutex> lock(m_abilityMutex);
    auto frame = std::make_shared<INodeAbility::FrameState>();
    if(!m_bFlash)
    {
        return frame;
    }
    if(!m_bStartTimeSet)
    {
        m_flashStartTime = static_cast<float>(osg::Timer::instance()->time_s());
        m_bStartTimeSet = true;
    }
    const int frequency = m_nFlashHZ <= 0 ? -1 :
                          (m_nFlashHZ > 60 ? 60 : m_nFlashHZ);
    frame->stateBits = FLASH_DRAW_STATE;
    frame->uniforms.emplace_back(new osg::Uniform(
                                     "flashStartTime",m_flashStartTime));
    frame->uniforms.emplace_back(new osg::Uniform(
                                     "flashDurTime",.5f / frequency));
    frame->uniforms.emplace_back(new osg::Uniform(
                                     "flashIntervalTime",1.f / frequency));
    frame->uniforms.emplace_back(new osg::Uniform(
                                     "flashColor",osg::Vec4(
                                         m_stFlahColor.fR,m_stFlahColor.fG,
                                         m_stFlahColor.fB,m_stFlahColor.fA)));
    return frame;
}

#ifndef CFLASHABILITY_H
#define CFLASHABILITY_H
#include <osg/Group>
#include <osgEarth/VirtualProgram>
#include <Ability/IFlashAbility.h>
#include "ImplNodeAbility.hpp"

class CFlashAbility : public ImplNodeAbility<IFlashAbility>
{
public:
    /**
     * @brief 初始化能力
     */
    void InitAbility() override;

    /**
     * @brief 移除能力
     */
    void RemoveAbility() override;

    /**
     * @brief 更新能力
     */
    void UpdateAbility() override;

    std::shared_ptr<const INodeAbility::FrameState> CaptureFrame() override;
    unsigned StateBits() const override;
protected:
    void FlashStatusChanged() override{AbilityStatusChanged();}
    void FlashColorChanged() override{AbilityStatusChanged();}
    void FlashFlashChanged() override{AbilityStatusChanged();}
protected:
    float m_flashStartTime{};
    bool m_bStartTimeSet{false};
};

#endif // CFLASHABILITY_H

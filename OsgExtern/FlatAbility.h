#ifndef CFLATABILITY_H
#define CFLATABILITY_H
#include <map>
#include <Ability/IFlatAbility.h>
#include "ImplNodeAbility.hpp"

class CFlatAbility:public ImplNodeAbility<IFlatAbility>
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

    /**
     * @brief 添加洞
     */
    int AddHole(const FlatArea& flatArea) override;

    /**
     * @brief 移除洞
     */
    bool RemoveHole(int nIndex) override;
protected:
    std::map<int,FlatArea> m_mapId2Hole;
    bool m_enabled{true};
};

#endif // CFLATABILITY_H

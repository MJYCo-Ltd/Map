#ifndef INTERFACE_FLASH_ABILITY_HEARDER_H
#define INTERFACE_FLASH_ABILITY_HEARDER_H

#include <SceneGraph/SceneType.h>
#include <SceneGraph/INodeAbility.h>

/**
 * @brief 场景节点类
 */
class IFlashAbility:public INodeAbility
{
public:

    /**
     * @brief 转换成本类型
     * @return
     */
    IFlashAbility* AsFlashAbility(){return(this);}

    /**
     * @brief 设置闪烁颜色
     * @param rColor
     */
    void SetFlashColor(const SceneColor& rColor)
    {
        {
            std::lock_guard<std::mutex> lock(m_abilityMutex);
            if(rColor == m_stFlahColor)
            {
                return;
            }
            m_stFlahColor = rColor;
        }
        FlashColorChanged();
    }
    SceneColor GetFlashColor()const
    {
        std::lock_guard<std::mutex> lock(m_abilityMutex);
        return m_stFlahColor;
    }

    /**
     * @brief 设置闪烁频率
     * @param nHZ > 60 将不再增加 nHZ <=0 将保持FlashColor不变即实现变色功能
     */
    void SetFlashFreq(int nHZ)
    {
        if(nHZ > 60)
        {
            nHZ = 60;
        }
        {
            std::lock_guard<std::mutex> lock(m_abilityMutex);
            if(nHZ == m_nFlashHZ)
            {
                return;
            }
            m_nFlashHZ = nHZ;
        }
        FlashStatusChanged();
    }
    int GetFlashFreq()
    {
        std::lock_guard<std::mutex> lock(m_abilityMutex);
        return m_nFlashHZ;
    }

    /**
     * @brief 是否开始闪烁
     */
    void SetFlash(bool bFlash)
    {
        {
            std::lock_guard<std::mutex> lock(m_abilityMutex);
            if(bFlash == m_bFlash)
            {
                return;
            }
            m_bFlash = bFlash;
        }
        FlashFlashChanged();
    }
    bool IsFlash()
    {
        std::lock_guard<std::mutex> lock(m_abilityMutex);
        return m_bFlash;
    }
protected:
    virtual ~IFlashAbility(){}

    virtual void FlashStatusChanged()=0;
    virtual void FlashColorChanged()=0;
    virtual void FlashFlashChanged()=0;
protected:
    bool         m_bFlash{true};
    SceneColor   m_stFlahColor{1.f,0.f,0.f,1.f};
    int          m_nFlashHZ{1};
};

#endif //INTERFACE_FLASH_ABILITY_HEARDER_H

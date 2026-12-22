#ifndef INTERFACE_SCENE_FLASH_GROUP_HEARDER_H
#define INTERFACE_SCENE_FLASH_GROUP_HEARDER_H

#include <SceneGraph/ISceneGroup.h>

/**
 * @brief 场景节点类
 */
class ISceneFlashGroup:public ISceneGroup
{
public:
    CONSTRUCTOR(ISceneFlashGroup,ISceneGroup)

    /**
     * @brief 转换成本类型
     * @return
     */
    ISceneFlashGroup* AsSceneFlashGroup(){return(this);}

    /**
     * @brief 设置闪烁颜色
     * @param rColor
     */
    void SetFlashColor(const SceneColor& rColor){std::lock_guard<std::mutex> lock(m_propertyMutex);JUDGE_EQUAL_CALL_FUNCTION(rColor,m_stFlahColor,FlashColorChanged)}
    SceneColor GetFlashColor()const{std::lock_guard<std::mutex> lock(m_propertyMutex);return(m_stFlahColor);}

    /**
     * @brief 设置闪烁频率
     * @param nHZ
     */
    void SetFlashFreq(float fHZ){std::lock_guard<std::mutex> lock(m_propertyMutex);if(fHZ > 0 && fHZ < 30 && fabs(fHZ - m_fFlashHZ)>1e-7){m_fFlashHZ=fHZ;FlashStatusChanged();}}
    float  GetFlashFreq(){std::lock_guard<std::mutex> lock(m_propertyMutex);return(m_fFlashHZ);}

    /**
     * @brief 是否开始组闪烁；下一帧生效，不影响手工状态或子节点自身闪烁能力
     */
    void SetFlash(bool bFlash){std::lock_guard<std::mutex> lock(m_propertyMutex);JUDGE_EQUAL_CALL_FUNCTION(bFlash,m_bFlash,FlashFlashChanged)}
    bool IsFlash(){std::lock_guard<std::mutex> lock(m_propertyMutex);return(m_bFlash);}
protected:
    virtual ~ISceneFlashGroup(){}

    virtual void FlashStatusChanged()=0;
    virtual void FlashColorChanged()=0;
    virtual void FlashFlashChanged()=0;
protected:
    bool         m_bFlash{true};
    SceneColor   m_stFlahColor{1.f,0.f,0.f,1.f};
    float        m_fFlashHZ{1.f};
};

#endif //INTERFACE_SCENE_FLASH_GROUP_HEARDER_H

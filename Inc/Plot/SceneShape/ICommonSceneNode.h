#ifndef INTERFACE_COMMON_SCENE_NODE_HEARDER_H
#define INTERFACE_COMMON_SCENE_NODE_HEARDER_H

#include <SceneGraph/ISceneNode.h>

/**
 * @brief 场景节点类
 */
class ICommonSceneNode:public ISceneNode
{
public:
    CONSTRUCTOR(ICommonSceneNode,ISceneNode)

    /**
     * @brief 设置节点是否可以被点选
     */
    void SetCanPick(bool bCanPick)
    {
        std::lock_guard<std::mutex> lock(m_propertyMutex);
        if(m_bCanPick != bCanPick)
        {
            m_bCanPick = bCanPick;
            PickStateChanged();
        }
    }
    bool CanPick()
    {
        std::lock_guard<std::mutex> lock(m_propertyMutex);
        return m_bCanPick;
    }
    unsigned int PickID()
    {
        std::lock_guard<std::mutex> lock(m_propertyMutex);
        return m_unID;
    }
    bool MatchesPickID(unsigned int id)
    {
        std::lock_guard<std::mutex> lock(m_propertyMutex);
        return m_bCanPick && m_unID != 0 && m_unID == id;
    }

    /**
     * @brief 设置节点是否开启光照
     */
    void OpenLight(bool bOpen)
    {
        {
            std::lock_guard<std::mutex> lock(m_propertyMutex);
            if(m_bOpenLight == bOpen)
            {
                return;
            }
            m_bOpenLight = bOpen;
            LightChanged();
        }
        PublishCurrentLight();
    }
    bool IsOpenLight() const
    {
        std::lock_guard<std::mutex> lock(m_propertyMutex);
        return m_bOpenLight;
    }

    /**
     * @brief 设置节点是否开启裁剪
     */
    void OpenCull(bool bOpen)
    {
        std::lock_guard<std::mutex> lock(m_propertyMutex);
        if(m_bOpenCull != bOpen)
        {
            m_bOpenCull = bOpen;
            CullChanged();
        }
    }
    bool isOpenCull()
    {
        std::lock_guard<std::mutex> lock(m_propertyMutex);
        return m_bOpenCull;
    }

    /**
     * @brief 设置节点总是显示
     */
    virtual void AlwasOnTop(bool bOpen)=0;
    bool IsAlwasOnTop()const
    {
        std::lock_guard<std::mutex> lock(m_propertyMutex);
        return m_bShowTop;
    }

    /**
     * @brief 获取或者创建能力
     * @return 指定类型的能力，如果是复合能力，则返回设置的能力中
     *         最小值对应的能力
     * @attention 如果传入的类型是复合类型，那么会创建出来所有的能力
     *            仅创建已支持项，返回其中最小值对应的能力。
     *            返回借用指针，移除能力或退役节点前调用方须停止使用。
     */
    virtual INodeAbility* GetOrCreateAbility(ABILITY_TYPE)=0;
    virtual bool RemoveAbility(ABILITY_TYPE)=0;

    /**
     * @brief 能力更改
     */
    virtual void AbilityChanged()=0;

    /**
     * @brief 合并状态
     * @param uState
     */
    virtual void MergeStateSet(unsigned uState)=0;
    virtual void RemoveStateSet(unsigned uState)=0;
    virtual unsigned StateSet()=0;
    ICommonSceneNode* AsCommonSceneNode() override{return(this);}
protected:
    // 重入与并发请求由单个派发循环补发最新值，回调不持属性锁。
    void PublishCurrentLight()
    {
        std::unique_lock<std::mutex> lock(m_propertyMutex);
        ++m_lightRevision;
        if(m_lightNotifying) return;
        m_lightNotifying = true;
        for(;;)
        {
            const auto revision = m_lightRevision;
            const bool open = m_bOpenLight;
            lock.unlock();
            NotifyLightChanged(open);
            lock.lock();
            if(revision == m_lightRevision) break;
        }
        m_lightNotifying = false;
    }
    virtual ~ICommonSceneNode(){}
    virtual void PickStateChanged()=0;
    virtual void LightChanged()=0;
    virtual void NotifyLightChanged(bool){}
    virtual void ShowTopChanged()=0;
    virtual void CullChanged()=0;

protected:
    ABILITY_TYPE m_emAbility{NO_ABILITY};
    bool         m_bCanPick{false};
    bool         m_bOpenLight{false};
    bool         m_lightNotifying{false};
    unsigned long long m_lightRevision{};
    bool         m_bShowTop{false};
    bool         m_bOpenCull{true};
    unsigned int m_unID{};
};

#endif  // INTERFACE_COMMON_SCENE_NODE_HEARDER_H

#ifndef INTERFACE_SCENE_NODE_HEARDER_H
#define INTERFACE_SCENE_NODE_HEARDER_H

#include <SceneGraph/SceneType.h>
#include <mutex>

class ISceneGraph;
class IMap;
class IHudNode;
class ISceneGroup;
class ISceneLodGroup;
class ISceneAbility;
class ISceneFlashGroup;
class ISceneScaleGroup;
class ISceneCameraGroup;
class ISceneAttitudeGroup;
class ISceneScreenGroup;
class ISceneVisualGroup;
class INodeAbility;
class ICommonSceneNode;

class ISceneModel;
class IOsgSceneNode;

class IMapSceneNode;

/**
 * @brief 场景节点类
 */
class ISceneNode
{
    friend class CMapNodeFactory;
public:
    CONSTRUCTOR(ISceneNode,m_pSceneGraph)

    /**
     * @brief 获取节点绑定的场景
     * @return
     */
    const ISceneGraph* GetBoundSceneGraph() const{return(m_pSceneGraph);}

    /**
     * @brief 设置节点可见
     */
    void SetVisible(bool bVisible)
    {
        {
            std::lock_guard<std::mutex> lock(m_propertyMutex);
            if(m_bVisible == bVisible)
            {
                return;
            }
            m_bVisible = bVisible;
            VisibleChanged();
        }
        // 附着通知保持同步，但不得在属性锁内调用其他业务对象。
        std::unique_lock<std::mutex> lock(m_propertyMutex);
        ++m_visibleRevision;
        if(m_visibleNotifying) return;
        m_visibleNotifying = true;
        for(;;)
        {
            const auto revision = m_visibleRevision;
            const bool visible = m_bVisible;
            lock.unlock();
            NotifyVisibleChanged(visible);
            lock.lock();
            if(revision == m_visibleRevision) break;
        }
        m_visibleNotifying = false;
    }
    bool IsVisible() const
    {
        std::lock_guard<std::mutex> lock(m_propertyMutex);
        return m_bVisible;
    }

    /**
     * @brief 转换成想要的类型
     * @return
     */
    virtual ISceneGroup* AsSceneGroup(){return(nullptr);}
    virtual ISceneModel* AsSceneModel(){return(nullptr);}
    virtual ISceneLodGroup* AsSceneLodGroup(){return(nullptr);}
    virtual ISceneScaleGroup* AsSceneScaleGroup(){return(nullptr);}
    virtual ISceneFlashGroup* AsSceneFlashGroup(){return(nullptr);}
    virtual ISceneAttitudeGroup* AsSceneAttitudeGroup(){return(nullptr);}
    virtual ISceneCameraGroup* AsSceneCameraGroup(){return(nullptr);}
    virtual ISceneScreenGroup* AsSceneScreenGroup(){return(nullptr);}
    virtual ISceneVisualGroup* AsSceneVisualGroup(){return(nullptr);}
    virtual ISceneAbility* AsSceneAbility(){return(nullptr);}
    virtual IMapSceneNode* AsMapSceneNode(){return(nullptr);}
    virtual IOsgSceneNode* AsOsgSceneNode(){return(nullptr);}
    virtual ICommonSceneNode* AsCommonSceneNode(){return(nullptr);}
    virtual IHudNode* AsHudNode(){return(nullptr);}
    virtual IMap* AsIMap(){return(nullptr);}
protected:
    virtual ~ISceneNode(){}
    virtual void VisibleChanged()=0;
    virtual void NotifyVisibleChanged(bool){}

protected:
    mutable std::mutex m_propertyMutex;
    ISceneGraph* m_pSceneGraph{};
    bool         m_bVisible{true};
    bool         m_visibleNotifying{false};
    unsigned long long m_visibleRevision{};
};

#endif

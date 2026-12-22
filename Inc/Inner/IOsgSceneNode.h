#ifndef INTERFACE_OSG_SCENE_NODE_H
#define INTERFACE_OSG_SCENE_NODE_H
#include <osg/Group>
#include <osg/StateSet>
#include <memory>
#include <mutex>
#include <thread>
#include <map>
#include <Inner/ThreadSafety/ObserverList.h>

class IOsgSceneNode;

/**
 * @brief 场景依附节点
 */
class ISceneNodeAttach
{
public:
    ISceneNodeAttach(){}
    virtual ~ISceneNodeAttach(){}

    /**
     * @brief 显隐状态修改
     */
    virtual void NodeVisibleChanged(bool){}

    /**
     * @brief 增加到父节点
     */
    virtual void AddIntoParent(osg::Group*){}

    /**
     * @brief 从父节点移除
     */
    virtual void DelFromParent(osg::Group*){}

    /**
     * @brief 宿主退役，解除反向关联
     */
    virtual void AttachNodeRemoved(IOsgSceneNode*){}
};

/**
 * @brief Osg类型的场景节点
 */
class IOsgSceneNode
{
public:
    IOsgSceneNode(){}
    virtual ~IOsgSceneNode()
    {
        IOsgSceneNode::PrepareForRemoval();
    }

    /**
     * @brief 观察业务对象的生命周期，不延长 OSG 节点寿命
     */
    std::weak_ptr<void> GetLifetime() const{return std::atomic_load(&m_lifetime);}

    /**
     * @brief 登记不延长业务对象寿命；依附者销毁前须通过此登记退订
     */
    std::shared_ptr<ObserverList<ISceneNodeAttach>> AttachObservers() const
    {
        return m_allAttach;
    }

    /**
     * @brief 回调退役后、删除前解除关联，可重复调用
     */
    virtual void PrepareForRemoval()
    {
        {
            std::lock_guard<std::mutex> lock(m_attachMutex);
            if(m_attachRemovalPrepared)
            {
                return;
            }
            m_attachRemovalPrepared = true;
            m_attachClosing = true;
            std::atomic_store(&m_lifetime,std::shared_ptr<void>{});
        }
        m_allAttach->Notify([this](ISceneNodeAttach* one)
        {
            one->AttachNodeRemoved(this);
        });
        m_allAttach->Close();
    }

    /**
     * @brief 初始化节点
     */
    void Init(){if(!m_bInit){m_ownerThread = std::this_thread::get_id();m_bInit = true;InitNode();}}

    bool IsOnOwnerThread() const
    {
        return m_bInit && m_ownerThread == std::this_thread::get_id();
    }

    /**
     * @brief 初始化节点
     */
    virtual void InitNode(){m_pProgramNode=new osg::Group;}
    /**
     * @brief 获取显示节点
     * @return
     */
    osg::Node* GetOsgNode(){return(m_pRootNode);}

    /**
     * @brief 获取真正的根节点
     * @return
     */
    virtual osg::Node* GetRealNode(){return(m_pProgramNode);}

    /**
     * @brief 所属线程请求绑定或解除视域覆盖，覆盖对象本身作为身份
     */
    virtual void BindVisualOverlay(osg::StateSet* overlay)=0;
    virtual void UnbindVisualOverlay(osg::StateSet* overlay)=0;

    /**
     * @brief 设置是否可以定时删除
     * @param bTimerDelete
     */
    void SetCanDelete(bool bTimerDelete){m_bCanDelete = bTimerDelete;}

    /**
     * @brief 判断节点是可以删除
     * @return
     */
    bool CanDelete() const
    {
        return m_bCanDelete && m_bInit && m_pProgramNode.valid() &&
                m_pProgramNode->referenceCount()<2;
    }

    /**
     * @brief BindAttach
     */
    bool BindAttach(ISceneNodeAttach* pAttachNode)
    {
        std::lock_guard<std::mutex> lock(m_attachMutex);
        return !m_attachClosing && m_allAttach->Add(pAttachNode,false);
    }

    /**
     * @brief 移除依附者
     */
    bool RemoveAttach(ISceneNodeAttach* pAttachNode)
    {
        return m_allAttach->Remove(pAttachNode);
    }

    /**
     * @brief 添加到场景节点
     */
    void AddToGroup(osg::Group* pParent)
    {
        NotifyParentChanged(pParent,true);
    }

    void DelFromGroup(osg::Group* pParent)
    {
        NotifyParentChanged(pParent,false);
    }

protected:
    void NotifyParentChanged(osg::Group* parent,bool added)
    {
        const auto identity = std::make_shared<char>();
        {
            std::lock_guard<std::mutex> lock(m_attachMutex);
            if(added && m_attachClosing) return;
            m_parentNotifications[parent] = identity;
        }
        m_allAttach->Notify([this,parent,added,identity](ISceneNodeAttach* one)
        {
            {
                std::lock_guard<std::mutex> lock(m_attachMutex);
                auto found = m_parentNotifications.find(parent);
                if(found == m_parentNotifications.end() || found->second != identity) return;
            }
            if(added) one->AddIntoParent(parent);
            else one->DelFromParent(parent);
        });
        if(!added)
        {
            std::lock_guard<std::mutex> lock(m_attachMutex);
            auto found = m_parentNotifications.find(parent);
            if(found != m_parentNotifications.end() && found->second == identity)
                m_parentNotifications.erase(found);
        }
    }

protected:

    // 场景结构由所属线程维护；这里只关闭登记入口，不持锁等待回调。
    void BeginRemoval()
    {
        std::lock_guard<std::mutex> lock(m_attachMutex);
        m_attachClosing = true;
        std::atomic_store(&m_lifetime,std::shared_ptr<void>{});
    }

    /**
     * @brief 对节点,进行线程安全的操作
     */
    virtual void AddNode(osg::Group* pGroup,osg::Node* pNode)=0;
    virtual void DelNode(osg::Group* pGroup,osg::Node* pNode)=0;
	
protected:
    std::shared_ptr<void>       m_lifetime{std::make_shared<char>()};
    std::thread::id             m_ownerThread;
    bool                       m_bInit{false};
    bool                       m_bCanDelete{true};
    unsigned                   m_unStateSet{};
    osg::ref_ptr<osg::Node>    m_pRootNode;    /// 真实的节点
    osg::ref_ptr<osg::Group>   m_pProgramNode; /// 用于设置着色器程序的节点
    std::shared_ptr<ObserverList<ISceneNodeAttach>> m_allAttach{
        std::make_shared<ObserverList<ISceneNodeAttach>>()};
    std::mutex                 m_attachMutex;
    std::map<osg::Group*,std::shared_ptr<char>> m_parentNotifications;
    bool                       m_attachClosing{false};
    bool                       m_attachRemovalPrepared{false};
};
#endif

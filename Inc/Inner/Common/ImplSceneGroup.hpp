#ifndef IMPL_SCENE_GROUP_H
#define IMPL_SCENE_GROUP_H

#include <map>
#include <Inner/ImplCommonSceneNode.hpp>

/** 场景结构只在实际初始化线程增删；光照通知使用独立的登记资格。 */
template <typename T>
class ImplSceneGroup:public ImplCommonSceneNode<T>,public ISceneNodeAttach
{
    struct Child
    {
        std::weak_ptr<void> lifetime;
        osg::observer_ptr<osg::Node> node;
        IOsgSceneNode* osgnode{};
        std::shared_ptr<ObserverList<ISceneNodeAttach>> attaches;
        std::shared_ptr<char> identity{std::make_shared<char>()};
    };
public:
    CONSTRUCTOR(ImplSceneGroup,ImplCommonSceneNode<T>)

    ~ImplSceneGroup() override
    {
        this->BeginRemoval();
        m_lightChildren.Close();
        // 被动析构不访问可能已经析构的子业务对象。
        for(const auto& child : m_childNodes) child.second.attaches->Remove(this);
        m_childNodes.clear();
        ImplCommonSceneNode<T>::PrepareForRemoval();
    }

    void PrepareForRemoval() override
    {
        this->BeginRemoval();
        if(this->m_bRemovalPrepared || m_groupRemoving) return;
        m_groupRemoving = true;
        m_lightChildren.Close();
        // 关闭场景可能在初始化线程之外清理；内部撤销不走公开线程检查。
        while(!m_childNodes.empty()) RemoveRegistered(m_childNodes.begin()->first);
        ImplCommonSceneNode<T>::PrepareForRemoval();
    }

    bool AddSceneNode(ISceneNode* node) override
    {
        if(!this->IsOnOwnerThread() || this->GetLifetime().expired() ||
           node == nullptr || node == this || node->GetBoundSceneGraph() != T::m_pSceneGraph)
            return false;
        auto osgnode = node->AsOsgSceneNode();
        if(!osgnode || !osgnode->IsOnOwnerThread() || osgnode->GetLifetime().expired()) return false;
        auto group = node->AsSceneGroup();
        if(group && group->ContainsSceneNode(this)) return false;
        auto found = m_childNodes.find(node);
        if(found != m_childNodes.end())
        {
            auto lifetime = osgnode->GetLifetime();
            if(!found->second.lifetime.owner_before(lifetime) &&
               !lifetime.owner_before(found->second.lifetime)) return false;
            RemoveRegistered(node);
        }
        if(!osgnode->BindAttach(this)) return false;
        Child child;
        child.lifetime = osgnode->GetLifetime();
        child.node = osgnode->GetRealNode();
        child.osgnode = osgnode;
        child.attaches = osgnode->AttachObservers();
        const auto identity = child.identity;
        m_childNodes.emplace(node,std::move(child));
        m_lightChildren.Add(node);
        this->AddNode(m_pGroup.get(),osgnode->GetRealNode());
        InsertChildNode(node,osgnode->GetRealNode());
        found = m_childNodes.find(node);
        if(found == m_childNodes.end() || found->second.identity != identity) return false;
        // 外部通知最后执行；同步撤销/重加会获得新的成员身份。
        osgnode->AddToGroup(m_pGroup.get());
        found = m_childNodes.find(node);
        const bool retained = found != m_childNodes.end() && found->second.identity == identity;
        if(retained && this->IsOpenLight()) this->PublishCurrentLight();
        return retained;
    }

    bool RemoveSceneNode(ISceneNode* node) override
    {
        return this->IsOnOwnerThread() && node != nullptr && RemoveRegistered(node);
    }

    bool ContainsSceneNode(const ISceneNode* node) const override
    {
        if(!this->IsOnOwnerThread()) return false;
        if(node == this) return true;
        for(const auto& child : m_childNodes)
        {
            if(child.second.lifetime.expired()) continue;
            if(child.first == node) return true;
            auto group = child.first->AsSceneGroup();
            if(group && group->ContainsSceneNode(node)) return true;
        }
        return false;
    }

    void AttachNodeRemoved(IOsgSceneNode* host) override
    {
        for(const auto& child : m_childNodes)
        {
            if(child.second.osgnode == host)
            {
                RemoveRegistered(child.first,true);
                return;
            }
        }
    }

protected:
    bool RemoveRegistered(ISceneNode* node,bool retiring = false)
    {
        auto found = m_childNodes.find(node);
        if(found == m_childNodes.end()) return false;
        const auto child = found->second;
        m_childNodes.erase(found);
        // 先撤销资格并等待在途光照，再访问子节点或发布结构通知。
        m_lightChildren.Remove(node);
        child.attaches->Remove(this);
        osg::ref_ptr<osg::Node> real;
        child.node.lock(real);
        const bool alive = retiring || !child.lifetime.expired();
        if(alive) RemoveChildNode(node,real.get());
        if(real) this->DelNode(m_pGroup.get(),real.get());
        if(alive) child.osgnode->DelFromGroup(m_pGroup.get());
        return true;
    }

    bool IsChildAlive(ISceneNode* node) const
    {
        auto found = m_childNodes.find(node);
        return found != m_childNodes.end() && !found->second.lifetime.expired();
    }

    void InitNode() override
    {
        ImplCommonSceneNode<T>::InitNode();
        m_pGroup = new osg::Group;
        ImplCommonSceneNode<T>::SetOsgNode(m_pGroup.get());
    }

    void SetGroupNode(osg::Group* group)
    {
        m_pGroup = group;
        ImplSceneNode<T>::SetOsgNode(m_pGroup.get());
    }

    void NotifyLightChanged(bool open) override
    {
        m_lightChildren.Notify([open](ISceneNode* node)
        {
            auto common = node->AsCommonSceneNode();
            if(common) common->OpenLight(open);
        });
    }

    virtual void InsertChildNode(ISceneNode*,osg::Node*){}
    virtual void RemoveChildNode(ISceneNode*,osg::Node*){}
protected:
    std::map<ISceneNode*,Child> m_childNodes;
    ObserverList<ISceneNode> m_lightChildren;
    bool m_groupRemoving{false};
    osg::observer_ptr<osg::Group> m_pGroup;
};
#endif

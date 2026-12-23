#ifndef IMPL_SCENE_NODE_H
#define IMPL_SCENE_NODE_H

#include <algorithm>
#include <vector>
#include <osg/CopyOp>
#include <osgEarth/Registry>
#include <osgEarth/ObjectIndex>
#include <osgEarth/GLUtils>
#include <Inner/OsgExtern/OsgExtern.h>
#include <Inner/IOsgSceneNode.h>
#include <Inner/IRender.h>
#include <Inner/ILoadResource.h>
#include <SceneGraph/ISceneGraph.h>
#include <SceneGraph/SceneType.h>
#include <SceneGraph/INodeAbility.h>
#include <Inner/OsgExtern/NodeAbilityManager.h>

// Stored only on a private visual StateSet, identifying the callback we own.
struct VisualOverlayCullBinding final:public osg::Referenced
{
    explicit VisualOverlayCullBinding(osg::NodeCallback* value):callback(value){}
    osg::ref_ptr<osg::NodeCallback> callback;
};

/**
 *  实现ISceneNode所有的接口
 */
template <typename T>
class ImplSceneNode:public T,public IOsgSceneNode,public RenderCall
{
public:
    CONSTRUCTOR(ImplSceneNode,T)

    /**
     * @brief 释放占用的空间
     */
    virtual ~ImplSceneNode()
    {
        ImplSceneNode<T>::PrepareForRemoval();
        m_pProgramNode = nullptr;
    }

    void PrepareForRemoval() override
    {
        this->BeginRemoval();
        if(m_bRemovalPrepared)
        {
            return;
        }
        m_bRemovalPrepared = true;
        IOsgSceneNode::PrepareForRemoval();
        if(m_pProgramNode.valid())
        {
            T::m_pSceneGraph->SceneGraphRender()->AddUpdateOperation(
                        new RemoveFromeScene(m_pProgramNode.get()));
        }
    }

    /**
     * @brief 转换成OSG的指针
     * @return
     */
    IOsgSceneNode* AsOsgSceneNode(){return(this);}

    void BindVisualOverlay(osg::StateSet* overlay) override
    {
        std::lock_guard<std::mutex> lock(T::m_propertyMutex);
        m_requestedVisualOverlays.push_back(overlay);
        NodeChanged();
    }

    void UnbindVisualOverlay(osg::StateSet* overlay) override
    {
        std::lock_guard<std::mutex> lock(T::m_propertyMutex);
        auto found = std::find(m_requestedVisualOverlays.begin(),
                               m_requestedVisualOverlays.end(),overlay);
        if(found != m_requestedVisualOverlays.end())
        {
            m_requestedVisualOverlays.erase(found);
            NodeChanged();
        }
    }

protected:

    /// 初始化节点
    virtual void InitNode()
    {
        {
            std::lock_guard<std::mutex> lock(T::m_propertyMutex);
            m_frameVisible = T::m_bVisible;
            m_frameVisualOverlay = m_requestedVisualOverlays.empty() ?
                        nullptr : m_requestedVisualOverlays.back().get();
        }
        IOsgSceneNode::InitNode();
        ApplyFrameStateSet();
        m_bCallOne=true;
    }

    /**
     * @brief 设置节点
     * @param pNode
     */
    void SetOsgNode(osg::Node* pNode)
    {
        if(m_pRootNode.get() == pNode)
        {
            UpdateNodeMask();
            return;
        }

        if(m_pRootNode.valid())
        {
            m_pProgramNode->removeChild(m_pRootNode.get());
        }

        if(pNode != nullptr)
        {
            m_preMask = pNode->getNodeMask();
            m_pProgramNode->addChild(pNode);
        }

        m_pRootNode = pNode;
        UpdateNodeMask();
    }


    /**
     * @brief 节点更新回调
     */

    // 调用方持有继承链共用的属性锁；这里只交接请求，不访问 OSG 或其他对象。
    virtual void CaptureFrameProperties()
    {
        m_frameVisible = T::m_bVisible;
        m_frameVisibleChanged = m_bVisibleChanged;
        m_bVisibleChanged = false;
        auto overlay = m_requestedVisualOverlays.empty() ?
                    nullptr : m_requestedVisualOverlays.back().get();
        m_frameVisualChanged = m_frameVisualOverlay != overlay;
        if(m_frameVisualChanged)
        {
            m_frameVisualOverlay = overlay;
        }
    }

    void ApplyFrameVisibility()
    {
        if(m_frameVisibleChanged)
        {
            UpdateNodeMask();
        }
    }

    virtual bool HasFrameUniforms() const
    {
        return false;
    }

    virtual void ApplyFrameUniforms(osg::StateSet&)
    {
    }

    void ApplyFrameStateSet()
    {
        // The private StateSet owns just this binding's callback. Removing it
        // from the chain leaves horizon and application callbacks intact.
        auto previous=m_pProgramNode->getStateSet();
        if(previous)
            if(auto binding=dynamic_cast<VisualOverlayCullBinding*>(previous->getUserData()))
                m_pProgramNode->removeCullCallback(binding->callback);
        const unsigned state = m_unStateSet | m_frameAbilityState |
                (m_frameVisualOverlay.valid() ? unsigned(VISUAL_STATE) : 0u);
        osg::ref_ptr<osg::StateSet> stateSet =
                T::m_pSceneGraph->ResouceLoader()->GetOrCreateStateSet(state);
        if(m_frameVisualOverlay.valid() || HasFrameUniforms())
        {
            stateSet = stateSet.valid() ?
                        new osg::StateSet(*stateSet,osg::CopyOp::DEEP_COPY_USERDATA) :
                        new osg::StateSet;
        }
        if(m_frameVisualOverlay.valid())
        {
            // 只叠加视域纹理与 uniform，保留基础状态的透明渲染队列设置。
            stateSet->setTextureAttribute(1,m_frameVisualOverlay->getTextureAttribute(
                                              1,osg::StateAttribute::TEXTURE));
            for(const auto& one : m_frameVisualOverlay->getUniformList())
            {
                stateSet->addUniform(one.second.first.get(),one.second.second);
            }
            if(auto source=dynamic_cast<osg::NodeCallback*>(m_frameVisualOverlay->getUserData()))
            {
                auto callback=dynamic_cast<osg::NodeCallback*>(source->clone(osg::CopyOp::SHALLOW_COPY));
                stateSet->setUserData(new VisualOverlayCullBinding(callback));
                m_pProgramNode->addCullCallback(callback);
            }
        }
        if(stateSet.valid())
        {
            ApplyFrameUniforms(*stateSet);
        }
        m_pProgramNode->setStateSet(stateSet.get());
    }

    void FrameCall() override
    {
        {
            std::lock_guard<std::mutex> lock(T::m_propertyMutex);
            CaptureFrameProperties();
        }
        ApplyFrameVisibility();
        if(m_frameVisualChanged)
        {
            ApplyFrameStateSet();
            m_frameVisualChanged = false;
        }
    }

    virtual osg::Node::NodeMask VisibleNodeMask() const
    {
        return m_preMask;
    }

    void UpdateNodeMask()
    {
        if(m_pRootNode.valid())
        {
            m_pRootNode->setNodeMask(m_frameVisible ? VisibleNodeMask() : 0);
        }
    }

    /// 重写子类的函数
    void VisibleChanged() override
    {
        m_bVisibleChanged = true;
        NodeChanged();
    }

    void NotifyVisibleChanged(bool visible) override
    {
        /// 更改显隐状态
        m_allAttach->Notify([visible](ISceneNodeAttach* one)
        {
            one->NodeVisibleChanged(visible);
        });
    }

    void NodeChanged()
    {
        T::m_pSceneGraph->SceneGraphRender()->SubMessage(this);
    }

    void AddNode(osg::Group* pGroup,osg::Node* pNode)
    {
        T::m_pSceneGraph->SceneGraphRender()->AddUpdateOperation(new CModifyNode(pGroup,pNode,true));
    }

    void DelNode(osg::Group* pGroup,osg::Node* pNode)
    {
        T::m_pSceneGraph->SceneGraphRender()->AddUpdateOperation(new CModifyNode(pGroup,pNode,false));
    }

protected:
    unsigned m_frameAbilityState{};
    std::vector<osg::ref_ptr<osg::StateSet>> m_requestedVisualOverlays;
    osg::ref_ptr<osg::StateSet> m_frameVisualOverlay;
    bool m_frameVisualChanged{false};
    bool m_frameVisible{true};
    bool m_frameVisibleChanged{false};
    bool m_bVisibleChanged{false};
    bool m_bRemovalPrepared{false};
    osg::Node::NodeMask  m_preMask{-1u};
};

#endif // IMPL_SCENE_NODE_H

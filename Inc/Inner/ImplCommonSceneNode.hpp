#ifndef IMPL_COMMON_SCENE_NODE_H
#define IMPL_COMMON_SCENE_NODE_H

#include <memory>
#include <utility>
#include <osg/CopyOp>
#include <osg/StateSet>
#include <osg/observer_ptr>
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
#include <Inner/ImplSceneNode.hpp>
/**
 *  实现ISceneNode所有的接口
 */
template <typename T>
class ImplCommonSceneNode:public ImplSceneNode<T>
{
public:
    CONSTRUCTOR(ImplCommonSceneNode,ImplSceneNode<T>)

    ~ImplCommonSceneNode() override
    {
        ImplCommonSceneNode<T>::PrepareForRemoval();
    }

    void PrepareForRemoval() override
    {
        this->BeginRemoval();
        if(this->m_bRemovalPrepared)
        {
            return;
        }
        ClearPickState();
        std::map<ABILITY_TYPE,std::shared_ptr<INodeAbility>> abilities;
        std::vector<std::shared_ptr<INodeAbility>> retired;
        {
            std::lock_guard<std::mutex> lock(T::m_propertyMutex);
            m_abilitiesRetired = true;
            abilities.swap(m_mapAbility);
            retired.swap(m_retiredAbilities);
            T::m_emAbility = NO_ABILITY;
        }
        for(const auto& one : abilities)
        {
            one.second->BoundNode(nullptr);
        }
        for(const auto& one : retired)
        {
            one->BoundNode(nullptr);
        }
        m_frameAbilities.clear();
        this->m_frameAbilityState = 0;
        ImplSceneNode<T>::PrepareForRemoval();
    }

protected:

    void InitNode() override
    {
        {
            std::lock_guard<std::mutex> lock(T::m_propertyMutex);
            m_frameCanPick = T::m_bCanPick;
            m_frameOpenLight = T::m_bOpenLight;
            m_frameOpenCull = T::m_bOpenCull;
            // 初始化位与初始化前收到的外部请求合并，不能覆盖任一方。
            m_requestedStateSet =
                    (ImplSceneNode<T>::m_unStateSet & ~m_pendingStateMask) |
                    (m_requestedStateSet & m_pendingStateMask);
            ImplSceneNode<T>::m_unStateSet = m_requestedStateSet;
        }
        ImplSceneNode<T>::InitNode();
        ImplSceneNode<T>::m_pProgramNode->setCullingActive(m_frameOpenCull);
    }

    void ClearPickState()
    {
        auto pObjectIndex = osgEarth::Registry::instance()->getObjectIndex();
        if(m_pPickNode.valid())
        {
            ClearObjectID(m_pPickNode.get());
        }
        unsigned int id;
        {
            std::lock_guard<std::mutex> lock(T::m_propertyMutex);
            id = T::m_unID;
            T::m_unID = 0;
        }
        if(id != 0)
        {
            pObjectIndex->remove(id);
        }
        m_pPickNode = nullptr;
    }

    void ClearObjectID(osg::Node* pNode)
    {
        auto pStateSet = pNode->getStateSet();
        if(pStateSet != nullptr)
        {
            if(pStateSet->referenceCount() > 1)
            {
                pStateSet = new osg::StateSet(*pStateSet,osg::CopyOp::SHALLOW_COPY);
                pNode->setStateSet(pStateSet);
            }
            pStateSet->removeUniform(
                        osgEarth::Registry::instance()->getObjectIndex()->getObjectIDUniformName());
        }
    }

    bool SetFrameState(unsigned bits,bool enabled)
    {
        unsigned& state = ImplSceneNode<T>::m_unStateSet;
        const unsigned updated = enabled ? (state | bits) : (state & ~bits);
        {
            std::lock_guard<std::mutex> lock(T::m_propertyMutex);
            // 只合并本次内部请求涉及的位，保留帧开始后收到的外部请求。
            const unsigned writable = bits & ~m_pendingStateMask;
            m_requestedStateSet = enabled ?
                        (m_requestedStateSet | writable) :
                        (m_requestedStateSet & ~writable);
        }
        if(state == updated)
        {
            return false;
        }
        state = updated;
        m_bStateChanged = true;
        return true;
    }

    /**
     * @brief 合并状态集合
     */
    void MergeStateSet(unsigned uState)
    {
        std::lock_guard<std::mutex> lock(T::m_propertyMutex);
        m_requestedStateSet |= uState;
        m_pendingStateMask |= uState;
        this->NodeChanged();
    }

    /**
     * @brief 移除状态集合
     */
    void RemoveStateSet(unsigned uState)
    {
        std::lock_guard<std::mutex> lock(T::m_propertyMutex);
        m_requestedStateSet &= ~uState;
        m_pendingStateMask |= uState;
        this->NodeChanged();
    }

    unsigned StateSet() override
    {
        std::lock_guard<std::mutex> lock(T::m_propertyMutex);
        unsigned state = m_requestedStateSet;
        for(const auto& one : m_mapAbility)
        {
            state |= one.second->StateBits();
        }
        return state |
                (this->m_requestedVisualOverlays.empty() ? 0u : unsigned(VISUAL_STATE));
    }


    virtual void UpdateNodeFrame(){}

    void CaptureFrameProperties() override
    {
        ImplSceneNode<T>::CaptureFrameProperties();
        m_frameCanPick = T::m_bCanPick;
        m_frameOpenLight = T::m_bOpenLight;
        m_frameOpenCull = T::m_bOpenCull;
        m_framePickStateChanged = std::exchange(m_bPickStateChanged,false);
        m_frameLightingChanged = std::exchange(m_bLightingChanged,false);
        m_frameCullChanged = std::exchange(m_bCullChanged,false);
        m_frameAbilityChanged = std::exchange(m_bAbilityChanged,false);
        if(m_frameAbilityChanged)
        {
            this->m_frameAbilityState = 0;
            for(const auto& one : m_mapAbility)
            {
                auto frame = one.second->CaptureFrame();
                if(frame)
                {
                    this->m_frameAbilityState |= frame->stateBits;
                }
                m_frameAbilities.push_back({one.second,std::move(frame)});
            }
        }
        m_bShowTopChanged = false;
        m_frameStateMask = std::exchange(m_pendingStateMask,0u);
        m_frameStateSet = m_requestedStateSet;
    }

    /**
     * @brief 节点更新回调
     */
    void FrameCall() override final
    {
        // 上帧与已移除对象保活到本帧提交完成，析构时不持属性锁。
        std::vector<AbilityFrame> previousAbilities;
        std::vector<std::shared_ptr<INodeAbility>> retired;
        {
            std::lock_guard<std::mutex> lock(T::m_propertyMutex);
            if(m_bAbilityChanged)
            {
                previousAbilities.swap(m_frameAbilities);
            }
            this->CaptureFrameProperties();
            retired.swap(m_retiredAbilities);
        }

        // 外部位请求按本批掩码合并，保留其他内部状态位。
        const unsigned state =
                (ImplSceneNode<T>::m_unStateSet & ~m_frameStateMask) |
                (m_frameStateSet & m_frameStateMask);
        if(state != ImplSceneNode<T>::m_unStateSet)
        {
            ImplSceneNode<T>::m_unStateSet = state;
            m_bStateChanged = true;
        }
        if(m_frameLightingChanged)
        {
            SetFrameState(LIGHTING_STATE,m_frameOpenLight);
        }

        UpdateNodeFrame();

        auto pRootNode = ImplSceneNode<T>::m_pRootNode.get();
        if(m_framePickStateChanged ||
                (m_frameCanPick && m_pPickNode.get() != pRootNode))
        {
            auto pObjectIndex = osgEarth::Registry::instance()->getObjectIndex();
            ClearPickState();

            if(m_frameCanPick && pRootNode != nullptr)
            {
                // 隔离共享 StateSet，并让 tagNode 创建独立的 object ID uniform。
                ClearObjectID(pRootNode);
                const unsigned int id = pObjectIndex->tagNode(pRootNode,pRootNode);
                {
                    std::lock_guard<std::mutex> lock(T::m_propertyMutex);
                    T::m_unID = id;
                }
                m_pPickNode = pRootNode;
            }
            ImplSceneNode<T>::UpdateNodeMask();
        }

        ImplSceneNode<T>::ApplyFrameVisibility();
        if(m_frameCullChanged)
        {
            ImplSceneNode<T>::m_pProgramNode->setCullingActive(m_frameOpenCull);
        }

        /// 渲染状态修改
        if(m_bStateChanged || this->m_frameVisualChanged || m_frameAbilityChanged)
        {
            this->ApplyFrameStateSet();
            m_bStateChanged = false;
            this->m_frameVisualChanged = false;
        }
    }

    bool HasFrameUniforms() const override
    {
        if(ImplSceneNode<T>::HasFrameUniforms())
        {
            return true;
        }
        for(const auto& one : m_frameAbilities)
        {
            if(one.state && !one.state->uniforms.empty())
            {
                return true;
            }
        }
        return false;
    }

    void ApplyFrameUniforms(osg::StateSet& state) override
    {
        ImplSceneNode<T>::ApplyFrameUniforms(state);
        for(const auto& one : m_frameAbilities)
        {
            if(one.state)
            {
                for(const auto& uniform : one.state->uniforms)
                {
                    // 不修改原型或浅复制后共享的 uniform。
                    state.addUniform(new osg::Uniform(
                                         *uniform,osg::CopyOp::DEEP_COPY_ALL));
                }
            }
        }
    }

    osg::Node::NodeMask VisibleNodeMask() const override
    {
        return m_frameCanPick ? PICK_MASK : ImplSceneNode<T>::m_preMask;
    }

    void CullChanged()
    {
        m_bCullChanged = true;
        this->NodeChanged();
    }

    void PickStateChanged()SET_TRUE_NODE_UPDATE(m_bPickStateChanged)
    void LightChanged()SET_TRUE_NODE_UPDATE(m_bLightingChanged)
    void ShowTopChanged()SET_TRUE_NODE_UPDATE(m_bShowTopChanged)
    void AbilityChanged() override
    {
        std::lock_guard<std::mutex> lock(T::m_propertyMutex);
        m_bAbilityChanged = true;
        this->NodeChanged();
    }

    virtual void AlwasOnTop(bool bOpen)
    {
        std::lock_guard<std::mutex> lock(T::m_propertyMutex);
        T::m_bShowTop = bOpen;
        m_requestedStateSet = bOpen ?
                    (m_requestedStateSet | DEPTH_TEST_OFF) :
                    (m_requestedStateSet & ~DEPTH_TEST_OFF);
        m_pendingStateMask |= DEPTH_TEST_OFF;
        ShowTopChanged();
    }

    ///创建一个能力
    INodeAbility* GetOrCreateAbility(ABILITY_TYPE type)
    {
        const ABILITY_TYPE supported[] = {FLASH_ABILITY,FLAT_ABILITY};
        unsigned missing = 0;
        {
            std::lock_guard<std::mutex> lock(T::m_propertyMutex);
            if(m_abilitiesRetired)
            {
                return nullptr;
            }
            for(const auto abilityType : supported)
            {
                if((type & abilityType) &&
                        m_mapAbility.find(abilityType) == m_mapAbility.end())
                {
                    missing |= unsigned(abilityType);
                }
            }
        }

        std::map<ABILITY_TYPE,std::shared_ptr<INodeAbility>> candidates;
        for(const auto abilityType : supported)
        {
            if(!(missing & unsigned(abilityType)))
            {
                continue;
            }
            auto raw = CNodeAbilityManager::GetInstance()->CreateAbility(abilityType);
            if(raw == nullptr)
            {
                continue;
            }
            std::shared_ptr<INodeAbility> ability(raw,[](INodeAbility* value)
            {
                CNodeAbilityManager::GetInstance()->RemoveAbility(value);
            });
            // 绑定可能通知节点，不能持节点属性锁。
            ability->BoundNode(this);
            candidates.emplace(abilityType,std::move(ability));
        }

        INodeAbility* result = nullptr;
        {
            std::lock_guard<std::mutex> lock(T::m_propertyMutex);
            if(!m_abilitiesRetired)
            {
                bool changed = false;
                for(const auto abilityType : supported)
                {
                    if(!(type & abilityType))
                    {
                        continue;
                    }
                    auto found = m_mapAbility.find(abilityType);
                    if(found == m_mapAbility.end())
                    {
                        auto candidate = candidates.find(abilityType);
                        if(candidate == candidates.end())
                        {
                            continue;
                        }
                        found = m_mapAbility.emplace(
                                    abilityType,candidate->second).first;
                        candidate->second.reset();
                        T::m_emAbility = static_cast<ABILITY_TYPE>(
                                    unsigned(T::m_emAbility) | unsigned(abilityType));
                        changed = true;
                    }
                    if(result == nullptr)
                    {
                        result = found->second.get();
                    }
                }
                if(changed)
                {
                    m_bAbilityChanged = true;
                    this->NodeChanged();
                }
            }
        }
        for(const auto& one : candidates)
        {
            if(one.second)
            {
                one.second->BoundNode(nullptr);
            }
        }
        return result;
    }

    /// 移除能力
    bool RemoveAbility(ABILITY_TYPE type)
    {
        std::vector<std::shared_ptr<INodeAbility>> removed;
        {
            std::lock_guard<std::mutex> lock(T::m_propertyMutex);
            for(auto one = m_mapAbility.begin(); one != m_mapAbility.end();)
            {
                if(type & one->first)
                {
                    removed.push_back(one->second);
                    m_retiredAbilities.push_back(one->second);
                    T::m_emAbility = static_cast<ABILITY_TYPE>(
                                unsigned(T::m_emAbility) & ~unsigned(one->first));
                    one = m_mapAbility.erase(one);
                }
                else
                {
                    ++one;
                }
            }
            if(!removed.empty())
            {
                m_bAbilityChanged = true;
                this->NodeChanged();
            }
        }
        for(const auto& one : removed)
        {
            one->BoundNode(nullptr);
        }
        return !removed.empty();
    }

protected:
    struct AbilityFrame
    {
        std::shared_ptr<INodeAbility> ability;
        std::shared_ptr<const INodeAbility::FrameState> state;
    };

    osg::observer_ptr<osg::Node> m_pPickNode;
    bool m_frameCanPick{false};
    bool m_frameOpenLight{false};
    bool m_frameOpenCull{true};
    bool m_framePickStateChanged{false};
    bool m_frameLightingChanged{false};
    bool m_frameCullChanged{false};
    bool m_frameAbilityChanged{false};
    unsigned m_requestedStateSet{};
    unsigned m_pendingStateMask{};
    unsigned m_frameStateMask{};
    unsigned m_frameStateSet{};
    bool m_bPickStateChanged{false};
    bool m_bLightingChanged{false};
    bool m_bCullChanged{false};
    bool m_bShowTopChanged{false};
    bool m_bAbilityChanged{false};
    bool m_bStateChanged{false};
    bool m_abilitiesRetired{false};
    std::map<ABILITY_TYPE,std::shared_ptr<INodeAbility>> m_mapAbility;
    std::vector<std::shared_ptr<INodeAbility>> m_retiredAbilities;
    std::vector<AbilityFrame> m_frameAbilities;
};

#endif // IMPL_COMMON_SCENE_NODE_H

#ifndef IMPLNODEABILITY_HPP
#define IMPLNODEABILITY_HPP

#include <Plot/SceneShape/ICommonSceneNode.h>
#include <Inner/IOsgSceneNode.h>

template <typename T>
class ImplNodeAbility:public T
{
public:
    /**
     * @brief 初始化能力
     */
    virtual void InitAbility()=0;

    /**
     * @brief 移除能力
     */
    virtual void RemoveAbility()=0;

    /**
     * @brief 绑定场景节点
     * @param pNode 场景节点
     */
    void BoundNode(ICommonSceneNode* pNode) override
    {
        {
            std::lock_guard<std::mutex> lock(this->m_abilityMutex);
            if(m_pCommonSceneNode == pNode ||
                    (pNode != nullptr && m_pCommonSceneNode != nullptr))
            {
                return;
            }
            m_pCommonSceneNode = pNode;
        }
        if(pNode != nullptr)
        {
            pNode->AbilityChanged();
        }
    }

    /**
     * @brief 能力状态更改
     */
    void AbilityStatusChanged()
    {
        ICommonSceneNode* node;
        {
            std::lock_guard<std::mutex> lock(this->m_abilityMutex);
            node = m_pCommonSceneNode;
        }
        if(node != nullptr)
        {
            node->AbilityChanged();
        }
    }

    /**
     * @brief 更新节点的能力
     */
    void UpdateAbility() override
    {
        // 参数由节点在帧入口捕获，旧入口不再写入节点状态。
    }
protected:
    ICommonSceneNode* m_pCommonSceneNode{};
};

#endif // IMPLNODEABILITY_HPP

#ifndef IMPLNODEABILITY_HPP
#define IMPLNODEABILITY_HPP

#include <Plot/SceneShape/ICommonSceneNode.h>
#include <Inner/IOsgSceneNode.h>

#define SET_TRUE_ABILITY_UPDATE(VA) {VA=true;m_pCommonSceneNode->AbilityChanged();}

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
    void BoundNode(ICommonSceneNode* pNode)
    {
        if(nullptr != pNode && nullptr == m_pCommonSceneNode)
        {
            m_pCommonSceneNode = pNode;
            m_bNeedInit=true;
            m_pCommonSceneNode->AbilityChanged();
        }
    }

    /**
     * @brief 能力状态更改
     */
    void AbilityStatusChanged()
    {
        m_pCommonSceneNode->AbilityChanged();
    }

    /**
     * @brief 更新节点的能力
     */
    void UpdateAbility()
    {
        if(m_bNeedInit)
        {
            InitAbility();
            m_bNeedInit = false;
        }
    }
protected:
    ICommonSceneNode* m_pCommonSceneNode{};
    bool        m_bNeedInit{false};
};

#endif // IMPLNODEABILITY_HPP

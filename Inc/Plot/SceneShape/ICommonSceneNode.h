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
    void SetCanPick(bool bCanPick)JUDGE_EQUAL_CALL_FUNCTION(bCanPick,m_bCanPick,PickStateChanged)
    bool CanPick(){return(m_bCanPick);}
    unsigned int PickID(){return(m_unID);}

    /**
     * @brief 设置节点是否开启光照
     */
    void OpenLight(bool bOpen)JUDGE_EQUAL_CALL_FUNCTION(bOpen,m_bOpenLight,LightChanged)
    bool IsOpenLight() const{return(m_bOpenLight);}

    /**
     * @brief 设置节点是否开启裁剪
     */
    void OpenCull(bool bOpen)JUDGE_EQUAL_CALL_FUNCTION(bOpen,m_bOpenCull,CullChanged)
    bool isOpenCull(){return(m_bOpenCull);}

    /**
     * @brief 设置节点总是显示
     */
    virtual void AlwasOnTop(bool bOpen)=0;
    bool IsAlwasOnTop()const{return(m_bShowTop);}

    /**
     * @brief 获取或者创建能力
     * @return 指定类型的能力，如果是复合能力，则返回设置的能力中
     *         最小值对应的能力
     * @attention 如果传入的类型是复合类型，那么会创建出来所有的能力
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
    virtual unsigned& StateSet()=0;
    ICommonSceneNode* AsCommonSceneNode(){return(nullptr);}
protected:
    virtual ~ICommonSceneNode(){}
    virtual void PickStateChanged()=0;
    virtual void LightChanged()=0;
    virtual void ShowTopChanged()=0;
    virtual void CullChanged()=0;

protected:
    ABILITY_TYPE m_emAbility{NO_ABILITY};
    bool         m_bCanPick{false};
    bool         m_bOpenLight{false};
    bool         m_bShowTop{false};
    bool         m_bOpenCull{true};
    unsigned int m_unID{};
};

#endif  // INTERFACE_COMMON_SCENE_NODE_HEARDER_H

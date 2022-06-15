#ifndef IMPL_SCENE_NODE_H
#define IMPL_SCENE_NODE_H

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
        T::m_pSceneGraph->SceneGraphRender()->AddUpdateOperation(new RemoveFromeScene(m_pProgramNode));
        m_pProgramNode = nullptr;
    }

    /**
     * @brief 转换成OSG的指针
     * @return
     */
    IOsgSceneNode* AsOsgSceneNode(){return(this);}

protected:

    /// 初始化节点
    virtual void InitNode()
    {
        IOsgSceneNode::InitNode();
        m_pProgramNode->setStateSet(
                    T::m_pSceneGraph->ResouceLoader()->GetOrCreateStateSet(m_unStateSet));
        m_bCallOne=true;
    }

    /**
     * @brief 设置节点
     * @param pNode
     */
    void SetOsgNode(osg::Node* pNode)
    {
        if(m_pRootNode.valid())
        {
            m_pProgramNode->removeChild(m_pRootNode.get());
            pNode->setNodeMask(m_preMask);
        }
        else
        {
            m_preMask = pNode->getNodeMask();
        }

        m_pProgramNode->addChild(pNode);

        m_pRootNode = pNode;
    }


    /**
     * @brief 节点更新回调
     */

    /// 重写子类的函数
    void VisibleChanged()
    {
        if(T::m_bVisible)
        {
            m_pRootNode->setNodeMask(m_preMask);
        }
        else
        {
            m_pRootNode->setNodeMask(0);
        }

        /// 更改显隐状态
        for(auto one : m_allAttach)
        {
            one->NodeVisibleChanged(T::m_bVisible);
        }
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
    osg::Node::NodeMask  m_preMask{-1u};
};

#endif // IMPL_SCENE_NODE_H

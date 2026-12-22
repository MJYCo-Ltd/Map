#ifndef INTERFACE_SCENE_GROUP_HEARDER_H
#define INTERFACE_SCENE_GROUP_HEARDER_H

#include <Plot/SceneShape/ICommonSceneNode.h>

/**
 * @brief 场景组节点
 */
class ISceneGroup:public ICommonSceneNode
{
public:
    CONSTRUCTOR(ISceneGroup,ICommonSceneNode)

    /**
     * @brief
     * @return
     */
    ISceneGroup* AsSceneGroup(){return(this);}

    /**
     * @brief 添加场景节点
     * @attention 只有一个线程下的节点才能相互添加
     */
    virtual bool AddSceneNode(ISceneNode*)=0;

    // 所属线程查询业务 DAG，不依赖尚未执行的 OSG 操作。
    virtual bool ContainsSceneNode(const ISceneNode* node) const {return node == this;}

    /**
     * @brief 删除场景节点
     * @attention 移除场景节点
     */
    virtual bool RemoveSceneNode(ISceneNode*)=0;
protected:
    virtual ~ISceneGroup(){}
};

#endif//INTERFACE_SCENE_GROUP_HEARDER_H

#ifndef INTERFACE_SCENE_NODE_HEARDER_H
#define INTERFACE_SCENE_NODE_HEARDER_H

#include <SceneGraph/SceneType.h>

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
    void SetVisible(bool bVisible) JUDGE_EQUAL_CALL_FUNCTION(bVisible,m_bVisible,VisibleChanged)
    bool IsVisible() const{return(m_bVisible);}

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

protected:
    ISceneGraph* m_pSceneGraph{};
    bool         m_bVisible{true};
};

#endif

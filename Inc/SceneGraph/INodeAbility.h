#ifndef INTERFACE_NODE_ABILITY_HEARDER_H
#define INTERFACE_NODE_ABILITY_HEARDER_H

#include <memory>
#include <mutex>
#include <vector>
#include <osg/Uniform>

class IFlashAbility;
class IFlatAbility;
class ICommonSceneNode;

/**
 * @brief 场景节点类
 */
class INodeAbility
{
public:
    virtual ~INodeAbility(){}

    // 帧快照独立保存状态位与参数，提交后不再修改。
    struct FrameState
    {
        unsigned stateBits{};
        std::vector<osg::ref_ptr<osg::Uniform>> uniforms;
    };

    virtual std::shared_ptr<const FrameState> CaptureFrame(){return {};}
    virtual unsigned StateBits() const{return 0;}

    /**
     * @brief 更新能力
     */
    virtual void UpdateAbility()=0;

    /**
     * @brief 绑定场景节点
     */
    virtual void BoundNode(ICommonSceneNode*)=0;

    /**
     * @brief 转换成闪烁能力
     * @return
     */
    virtual IFlashAbility* AsFlashAbility(){return(nullptr);}
    virtual IFlatAbility* AsFlatAbility(){return(nullptr);}

protected:
    mutable std::mutex m_abilityMutex;
};

#endif //INTERFACE_NODE_ABILITY_HEARDER_H

#ifndef INTERFACE_MAP_LAYER_HEADER_H
#define INTERFACE_MAP_LAYER_HEADER_H
#include<string>
#include <memory>
#include "IMapSceneNode.h"

class IMapLayer
{
public:
    IMapLayer()=default;
    IMapLayer(const IMapLayer&)=delete;
    IMapLayer& operator=(const IMapLayer&)=delete;

    // 仅标识原实例；结构操作归所属线程，不延长图层寿命。
    std::weak_ptr<void> GetLifetime() const
    {
        return std::atomic_load(&m_lifetime);
    }

    /**
     * @brief 获取图层名字
     * @return
     */
    virtual const std::string& GetLayerName()=0;

    /**
     * @brief 添加节点
     */
    virtual unsigned int AddSceneNode(IMapSceneNode*)=0;

    /**
     * @brief 移除节点
     */
    virtual void RemoveSceneNode(IMapSceneNode*)=0;

    /**
     * @brief 清空所有的节点
     */
    virtual void Clear()=0;

    /**
     * @brief 控制图层显隐
     */
    virtual void SetVisible(bool)=0;

    /**
     * @brief 图层是否可见
     * @return
     */
    virtual bool IsVisible()=0;
protected:
    virtual ~IMapLayer(){InvalidateLifetime();}

    void InvalidateLifetime()
    {
        std::atomic_store(&m_lifetime,std::shared_ptr<void>{});
    }

private:
    std::shared_ptr<void> m_lifetime{std::make_shared<char>()};
};

#endif

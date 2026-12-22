#ifndef INTERFACE_MAP_LOCATION_HEARDER_H
#define INTERFACE_MAP_LOCATION_HEARDER_H

#include <Plot/Map/IMapSceneNode.h>
#include <memory>
/**
 * @brief 地图位置定位模型
 */
class IMapLocation:public IMapSceneNode
{
public:

    CONSTRUCTOR(IMapLocation,IMapSceneNode)

    /**
     * @brief 设置点的位置
     * @param rGeoPos
     */
    void SetGeoPos(const ScenePos& rGeoPos)
    {
        std::lock_guard<std::mutex> lock(m_propertyMutex);
        // 首次设置原点也需要生成定位矩阵。
        if(m_bGeoPosSet && rGeoPos == m_stGeoPos)
        {
            return;
        }
        m_stGeoPos = rGeoPos;
        m_bGeoPosSet = true;
        PosChanged();
    }
    ScenePos GeoPos()const
    {
        std::lock_guard<std::mutex> lock(m_propertyMutex);
        return m_stGeoPos;
    }

    /**
     * @brief 设置由SceneShpae创建的节点
     * @param pNode
     */
    virtual void SetSceneNode(ISceneNode* pNode)=0;
    // 关联查询和结构修改归所属线程，弱身份不提供并发裸指针保活。
    virtual ISceneNode* SceneNode(){return m_sceneNodeLifetime.expired() ? nullptr : m_pSceneNode;}
protected:
    virtual ~IMapLocation(){}

    /**
     * @brief PosChanged
     */
    virtual void PosChanged()=0;
protected:
    ISceneNode* m_pSceneNode{};
    std::weak_ptr<void> m_sceneNodeLifetime;
    ScenePos  m_stGeoPos{};
    bool m_bGeoPosSet{false};
};

#endif//INTERFACE_MAP_LOCATION_HEARDER_H

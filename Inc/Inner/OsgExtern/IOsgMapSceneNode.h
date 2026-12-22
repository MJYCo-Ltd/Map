#ifndef INTERFACE_OSG_MAP_SCENE_NODE_H
#define INTERFACE_OSG_MAP_SCENE_NODE_H
#include <Inner/OsgExtern/OsgExtern_Global.h>
#include <Plot/Map/IMap.h>
#include <osgEarth/MapNode>
#include <osgEarth/Terrain>
#include <osgEarth/Horizon>
#include <memory>
#include <mutex>
#include <vector>

struct OsgMapState
{
    MapType type{MAP_USER};
    osg::ref_ptr<osgEarth::MapNode> node;
    osg::ref_ptr<const osgEarth::SpatialReference> srs;
    osg::ref_ptr<osgEarth::Terrain> terrain;
    bool selfRotate{false};
    bool lockView{false};

    bool Is3D() const
    {
        return node.valid() && node->isGeocentric();
    }
};

class IOsgMapStateProvider
{
public:
    virtual ~IOsgMapStateProvider() = default;
    virtual OsgMapState CurrentMapState() const = 0;
};

inline OsgMapState ReadMapState(const IMap* map)
{
    auto provider = dynamic_cast<const IOsgMapStateProvider*>(map);
    return provider ? provider->CurrentMapState() : OsgMapState{};
}

class OSGEXTERNSHARED_EXPORT IOsgMapSceneNode
{
public:
    /**
     * @brief 更新地图
     * @param pMapNode
     */
    virtual void UpdateMapNode(){}

    // 仅提交本次挂接的弱凭证，由渲染帧同步当前地图。
    virtual void RequestMapUpdate(const std::weak_ptr<void>&){}

    /**
     * @brief 瓦片数据更新
     * @param key
     */
    virtual void TileDataChanged(const osgEarth::TileKey&){}

    // 仅请求帧调度，不处理瓦片或读取地图状态。
    virtual void TerrainTilesPending(){}

    struct MayTerrainCallback : public osgEarth::TerrainCallback
    {
        MayTerrainCallback(){}

        void SetMapSceneNode(IOsgMapSceneNode* pNode)
        {
            // 与调度共用锁，退订返回后不再调度节点。
            std::lock_guard<std::mutex> lock(m_mutex);
            m_pMapSceneNode = pNode;
            m_tiles.clear();
        }

        std::vector<osgEarth::TileKey> TakeTiles()
        {
            std::vector<osgEarth::TileKey> tiles;
            std::lock_guard<std::mutex> lock(m_mutex);
            tiles.swap(m_tiles);
            return tiles;
        }

        void onTileUpdate(const osgEarth::TileKey& key, osg::Node*, osgEarth::TerrainCallbackContext&)
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            if(m_pMapSceneNode != nullptr)
            {
                const bool needsSchedule = m_tiles.empty();
                m_tiles.push_back(key);
                if(needsSchedule)
                {
                    m_pMapSceneNode->TerrainTilesPending();
                }
            }
        }

    private:
        std::mutex m_mutex;
        IOsgMapSceneNode* m_pMapSceneNode{nullptr};
        std::vector<osgEarth::TileKey> m_tiles;
    };
public:
    static osg::ref_ptr<osgEarth::SpatialReference>       s_pWGS84;
};
#endif //INTERFACE_OSG_MAP_SCENE_NODE_H

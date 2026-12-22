#ifndef IMPL_OSG_MAP_SCENE_NODE_H
#define IMPL_OSG_MAP_SCENE_NODE_H
#include <osgEarth/Horizon>
#include <Inner/ImplSceneNode.hpp>
#include <Inner/OsgExtern/IOsgMapSceneNode.h>

class RemoveTerrainCullbackScene:public osg::Operation
{
public:
    RemoveTerrainCullbackScene(osgEarth::Terrain* pTerrain,
                               osgEarth::TerrainCallback* pTerrainCallback):
        m_pTerrain(pTerrain),
        m_pTerrainCallback(pTerrainCallback){}

    /**
     * @brief 回调
     */
    void operator()(osg::Object*)
    {
        if(m_pTerrain.valid() && m_pTerrainCallback.valid())
        {
            m_pTerrain->removeTerrainCallback(m_pTerrainCallback);
        }
    }
protected:
    osg::ref_ptr<osgEarth::Terrain>         m_pTerrain;
    osg::ref_ptr<osgEarth::TerrainCallback> m_pTerrainCallback;
};

template <typename T>
class ImplMapSceneNode:public ImplSceneNode<T>,public IOsgMapSceneNode
{
public:
    CONSTRUCTOR(ImplMapSceneNode,ImplSceneNode<T>)

    void UpdateMapNode() override
    {
        if(this->m_bRemovalPrepared)
        {
            return;
        }

        if(!m_bApplyingMapFrame)
        {
            std::lock_guard<std::mutex> lock(T::m_propertyMutex);
            // 直接换图覆盖此前请求；帧回调只消费已采样的凭证。
            m_bInitialMapUpdate = false;
            m_pendingMapUpdates.clear();
        }
        const auto state = ReadMapState(T::m_pSceneGraph->GetMap());
        if(m_pHorizonCullBack.valid())
        {
            m_pHorizonCullBack->setEnabled(state.Is3D());
        }

        if(m_pBoundTerrain.get() != state.terrain.get())
        {
            if(m_pTerrainCallback.valid())
            {
                // 先作废信箱，再退订；旧地形排队中的通知不会访问节点。
                m_pTerrainCallback->SetMapSceneNode(nullptr);
                if(m_pBoundTerrain.valid())
                {
                    T::m_pSceneGraph->SceneGraphRender()->AddUpdateOperation(
                                new RemoveTerrainCullbackScene(m_pBoundTerrain.get(),
                                                               m_pTerrainCallback.get()));
                }
                m_pTerrainCallback = nullptr;
            }

            m_pBoundTerrain = state.terrain;
            if(m_pBoundTerrain.valid())
            {
                m_pTerrainCallback = new MayTerrainCallback;
                m_pTerrainCallback->SetMapSceneNode(this);
                m_pBoundTerrain->addTerrainCallback(m_pTerrainCallback.get());
            }
        }

        m_frameTerrainChanged = true;
        ImplSceneNode<T>::NodeChanged();
    }

    void RequestMapUpdate(const std::weak_ptr<void>& attachment) override
    {
        std::lock_guard<std::mutex> lock(T::m_propertyMutex);
        if(this->GetLifetime().expired() || attachment.expired())
        {
            return;
        }
        m_pendingMapUpdates.push_back(attachment);
        ImplSceneNode<T>::NodeChanged();
    }

    void TerrainTilesPending() override
    {
        ImplSceneNode<T>::NodeChanged();
    }

    void PrepareForRemoval() override
    {
        this->BeginRemoval();
        if(this->m_bRemovalPrepared)
        {
            return;
        }
        {
            std::lock_guard<std::mutex> lock(T::m_propertyMutex);
            m_pendingMapUpdates.clear();
        }
        if(m_pTerrainCallback.valid())
        {
            m_pTerrainCallback->SetMapSceneNode(nullptr);
            if(m_pBoundTerrain.valid())
            {
                T::m_pSceneGraph->SceneGraphRender()->AddUpdateOperation(
                            new RemoveTerrainCullbackScene(m_pBoundTerrain.get(),
                                                           m_pTerrainCallback.get()));
            }
            m_pTerrainCallback = nullptr;
            m_pBoundTerrain = nullptr;
        }
        if(this->m_pRootNode.valid() && m_pHorizonCullBack.valid())
        {
            this->m_pRootNode->removeCullCallback(m_pHorizonCullBack.get());
        }
        m_pHorizonCullBack = nullptr;
        ImplSceneNode<T>::PrepareForRemoval();
    }

protected:
    ~ImplMapSceneNode() override
    {
        ImplMapSceneNode<T>::PrepareForRemoval();
    }

    void InitNode() override
    {
        ImplSceneNode<T>::InitNode();

        // 初次更新和后续瓦片通知均通过去重队列按需调度。
        ImplSceneNode<T>::NodeChanged();
    }

    /**
     * @brief 设置地图节点
     * @param pNode
     */
    void SetMapSceneNode(osg::Node* pNode)
    {
        if(!m_pHorizonCullBack.valid())
        {
            m_pHorizonCullBack = new osgEarth::HorizonCullCallback;
        }
        const auto state = ReadMapState(T::m_pSceneGraph->GetMap());
        m_pHorizonCullBack->setEnabled(state.Is3D());

        if(IOsgSceneNode::m_pRootNode.valid() && m_pHorizonCullBack.valid())
        {
            IOsgSceneNode::m_pRootNode->removeCullCallback(m_pHorizonCullBack.get());
        }

        if(nullptr != pNode)
        {
            pNode->addCullCallback(m_pHorizonCullBack.get());
        }

        ImplSceneNode<T>::SetOsgNode(pNode);
        m_bInitialMapUpdate = true;
    }

    /**
      * @brief 贴地类型修改
      */
    void TerrainTypeChanged()SET_TRUE_NODE_UPDATE(m_bTerrainTypeChanged)

    /**
      * @brief 贴地方式更改
      */
    virtual void UpdateTrerrain(){}

    void CaptureFrameProperties() override
    {
        ImplSceneNode<T>::CaptureFrameProperties();
        m_frameTerrainType = T::m_emType;
        m_frameTerrainChanged = m_frameTerrainChanged || m_bTerrainTypeChanged;
        m_bTerrainTypeChanged = false;
        m_frameInitialMapUpdate = m_bInitialMapUpdate;
        m_bInitialMapUpdate = false;
        m_frameMapUpdates.swap(m_pendingMapUpdates);
    }

    // 派生类在地图、地形和瓦片处理后统一应用本帧属性。
    virtual void ApplyMapFrameProperties(){}

    /**
     * @brief 重写回调
     */
    void FrameCall() final override
    {
        if(this->m_bRemovalPrepared)
        {
            return;
        }

        m_bApplyingMapFrame = true;
        {
            std::lock_guard<std::mutex> lock(T::m_propertyMutex);
            CaptureFrameProperties();
        }
        this->ApplyFrameVisibility();

        bool updateMap = m_frameInitialMapUpdate;
        if(!updateMap)
        {
            for(const auto& attachment : m_frameMapUpdates)
            {
                if(!attachment.expired())
                {
                    updateMap = true;
                    break;
                }
            }
        }
        // 锁外检查撤销；回调期间新写入的请求保留到下一帧。
        m_frameMapUpdates.clear();
        if(updateMap)
        {
            this->UpdateMapNode();
        }

        if(m_frameTerrainChanged)
        {
            m_frameTerrainChanged = false;
            UpdateTrerrain();
        }

        if(m_pTerrainCallback.valid())
        {
            // 取出后释放信箱锁，业务处理不会与地形退订形成锁反转。
            auto tiles = m_pTerrainCallback->TakeTiles();
            for(const auto& key : tiles)
            {
                this->TileDataChanged(key);
            }
        }
        ApplyMapFrameProperties();
        if(this->m_frameVisualChanged)
        {
            this->ApplyFrameStateSet();
            this->m_frameVisualChanged = false;
        }
        m_bApplyingMapFrame = false;
    }

protected:
    std::vector<std::weak_ptr<void>> m_pendingMapUpdates;
    std::vector<std::weak_ptr<void>> m_frameMapUpdates;
    bool m_bInitialMapUpdate{true};
    bool m_frameInitialMapUpdate{false};
    bool m_bApplyingMapFrame{false};
    bool m_bTerrainTypeChanged{false}; /// 贴地模式是否修改
    bool m_frameTerrainChanged{false};
    typename T::MAP_TERRAIN m_frameTerrainType{T::CLOSE_TERRAIN};
    osg::ref_ptr<MayTerrainCallback>            m_pTerrainCallback;
    osg::ref_ptr<osgEarth::Terrain>             m_pBoundTerrain;
    osg::ref_ptr<osgEarth::HorizonCullCallback> m_pHorizonCullBack;
};
#endif // IMPL_OSG_MAP_SHAPE_H

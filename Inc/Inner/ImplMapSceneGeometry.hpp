#ifndef IMPL_OSG_MAP_GEOMETRY_H
#define IMPL_OSG_MAP_GEOMETRY_H
#include <osgEarth/DrapeableNode>
#include <Inner/ImplMapSceneNode.hpp>
#include <Plot/SceneShape/IGeometry.h>
#include <Plot/NodeCreate.h>
#include <cmath>

template <typename T>
class ImplMapSceneGeometry:public ImplMapSceneNode<T>,public DealPoint
{
public:
    CONSTRUCTOR(ImplMapSceneGeometry,ImplMapSceneNode<T>)

    ~ImplMapSceneGeometry() override
    {
        ImplMapSceneGeometry<T>::PrepareForRemoval();
    }

    void PrepareForRemoval() override
    {
        this->BeginRemoval();
        if(this->m_bRemovalPrepared)
        {
            return;
        }
        UnbindGeometry();
        ImplMapSceneNode<T>::PrepareForRemoval();
    }

protected:

    template <typename Geometry>
    bool PrepareGeometryDependencies(const std::string& name,Geometry*& geometry)
    {
        if(this->m_pSceneGraph == nullptr)
        {
            return false;
        }
        auto dependency = PlotCreate::Node<Geometry>(
                    this->m_pSceneGraph->GetPlot(),name);
        if(dependency == nullptr ||
           dependency->GetBoundSceneGraph() != this->m_pSceneGraph)
        {
            return false;
        }
        auto node = dependency->AsOsgSceneNode();
        if(node == nullptr || node->GetRealNode() == nullptr ||
           node->GetLifetime().expired())
        {
            return false;
        }
        geometry = dependency;
        m_pPreparedGeometry = dependency;
        return true;
    }

    // 结构解绑归所属线程；转换回调的退出由登记自身同步。
    void UnbindGeometry()
    {
        auto geometry = m_pGeometry;
        auto lifetime = m_geometryLifetime;
        auto binding = std::move(m_geometryBinding);
        m_pGeometry = nullptr;
        m_geometryLifetime.reset();
        if(geometry != nullptr && !lifetime.expired())
        {
            geometry->ClearDealPoint(binding);
        }
        else if(binding)
        {
            binding->Close();
        }
    }

    void InitNode()
    {
        ImplMapSceneNode<T>::InitNode();

        /// 创建贴地节点
        m_pDrapeNode = new osgEarth::DrapeableNode;
        ImplMapSceneNode<T>::SetMapSceneNode(m_pDrapeNode.get());

        if(m_pPreparedGeometry != nullptr)
        {
            SetGeometry(m_pPreparedGeometry);
            m_pPreparedGeometry = nullptr;
        }
    }

    void UpdateMapNode() override
    {
        ImplMapSceneNode<T>::UpdateMapNode();

        // 新地图完成转换前隐藏旧投影。
        m_bCoordinatesValid = false;
        this->UpdateNodeMask();

        /// 如果有几何体
        if(nullptr != m_pGeometry && !m_geometryLifetime.expired())
        {
            m_pGeometry->NeedUpdate();
        }
    }

    /**
     * @brief 设置绘制几何体
     * @param 指定的绘制几何体
     */
    void SetGeometry(IGeometry* pGeometry)
    {
        if(pGeometry == nullptr || this->GetLifetime().expired())
        {
            return;
        }
        auto node = pGeometry->AsOsgSceneNode();
        if(node == nullptr || node->GetRealNode() == nullptr)
        {
            return;
        }
        auto lifetime = node->GetLifetime();
        if(lifetime.expired())
        {
            return;
        }
        UnbindGeometry();
        m_pGeometry=pGeometry;
        m_geometryLifetime = lifetime;
        m_geometryBinding = pGeometry->BindDealPoint(this);
        ImplSceneNode<T>::AddNode(m_pDrapeNode.get(),node->GetRealNode());
    }

    /**
     * @brief 瓦片数据更新
     * @param rTileKey
     */
    void TileDataChanged(const osgEarth::TileKey& rTileKey)
    {
        const auto state = ReadMapState(T::m_pSceneGraph->GetMap());
        /// 如果采用的是相对高程的数据，一旦瓦片数据更新，都需要重新计算
        if(state.Is3D() && T::RELATIVE_TERRAIN==this->m_frameTerrainType &&
           nullptr != m_pGeometry && !m_geometryLifetime.expired())
        {
            std::vector<ScenePos> rAllPos = m_pGeometry->GetMulPos();
            for(const ScenePos& one : rAllPos)
            {
                if(rTileKey.getExtent().contains(one.dX,one.dY,IOsgMapSceneNode::s_pWGS84))
                {
                    m_pGeometry->NeedUpdate();
                    break;
                }
            }
        }
    }

    /**
     * @brief 状态更改
     */
    void UpdateTrerrain()
    {
        const auto state = ReadMapState(T::m_pSceneGraph->GetMap());
        /// 根据高程类型选择是否开启贴地
        if(m_pDrapeNode.valid())
        {
            m_pDrapeNode->setDrapingEnabled(state.Is3D() &&
                                          T::CLOSE_TERRAIN == this->m_frameTerrainType);
        }
        if(m_pGeometry != nullptr && !m_geometryLifetime.expired())
        {
            m_pGeometry->NeedUpdate();
        }
    }

    /**
     * @brief 坐标转换
     * @return
     */
    bool Conversion(const std::vector<ScenePos>& vSourcePos, std::vector<ScenePos>& vAllPos)
    {
        const auto state = ReadMapState(T::m_pSceneGraph->GetMap());
        m_bCoordinatesValid = false;
        this->UpdateNodeMask();
        vAllPos.clear();
        if(!state.node.valid() || !state.srs.valid() ||
           !IOsgMapSceneNode::s_pWGS84.valid())
        {
            return false;
        }

        std::vector<osg::Vec3d> points;
        points.reserve(vSourcePos.size());
        for(const auto& one : vSourcePos)
        {
            if(!std::isfinite(one.dX) || !std::isfinite(one.dY) ||
               !std::isfinite(one.dZ) || one.dY < -90.0 || one.dY > 90.0)
            {
                return false;
            }

            double height = one.dZ;
            if(state.Is3D() && T::RELATIVE_TERRAIN == this->m_frameTerrainType &&
               state.terrain.valid())
            {
                double terrainHeight = 0.0;
                if(state.terrain->getHeight(IOsgMapSceneNode::s_pWGS84.get(),
                                           one.dX, one.dY, &terrainHeight) &&
                   std::isfinite(terrainHeight))
                {
                    height += terrainHeight;
                }
            }
            points.push_back(osg::Vec3d(one.dX, one.dY, height));
        }

        if(!points.empty() &&
           !IOsgMapSceneNode::s_pWGS84->transform(points, state.srs.get()))
        {
            return false;
        }

        std::vector<ScenePos> converted(vSourcePos);
        for(size_t index = 0; index < points.size(); ++index)
        {
            osg::Vec3d position = points[index];
            if(state.Is3D() &&
               !state.srs->transformToWorld(points[index], position))
            {
                return false;
            }
            if(!std::isfinite(position.x()) || !std::isfinite(position.y()) ||
               !std::isfinite(position.z()))
            {
                return false;
            }
            converted[index].dX = position.x();
            converted[index].dY = position.y();
            converted[index].dZ = position.z();
        }

        vAllPos.swap(converted);
        m_bCoordinatesValid = true;
        this->UpdateNodeMask();
        return true;
    }

    osg::Node::NodeMask VisibleNodeMask() const override
    {
        return m_bCoordinatesValid ?
                    ImplMapSceneNode<T>::VisibleNodeMask() : 0;
    }

protected:
   bool m_bCoordinatesValid{false};
   IGeometry* m_pPreparedGeometry{};
   IGeometry* m_pGeometry{};
   std::weak_ptr<void> m_geometryLifetime;
   IGeometry::DealPointBinding m_geometryBinding;
   osg::observer_ptr<osgEarth::DrapeableNode> m_pDrapeNode;
};

#endif // IMPL_OSG_MAP_SHAPE_H

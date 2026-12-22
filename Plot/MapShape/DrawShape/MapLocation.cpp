#include <Inner/OsgExtern/OsgExtern.h>
#include "MapLocation.h"
#include <cmath>

CMapLocation::~CMapLocation()
{
    CMapLocation::PrepareForRemoval();
}

void CMapLocation::PrepareForRemoval()
{
    BeginRemoval();
    if(m_bRemovalPrepared)
    {
        return;
    }
    SetSceneNode(nullptr);
    ImplMapSceneNode<IMapLocation>::PrepareForRemoval();
}

/// 更新地图节点
void CMapLocation::SetSceneNode(ISceneNode *pNode)
{
    if(pNode != nullptr && GetLifetime().expired())
    {
        return;
    }
    /// 如果两者不是同一个渲染器,则返回
    if(pNode != nullptr && pNode->GetBoundSceneGraph() != m_pSceneGraph)
    {
        return;
    }

    std::weak_ptr<void> lifetime;
    osg::ref_ptr<osg::Node> nextNode;
    if(pNode != nullptr)
    {
        auto node = pNode->AsOsgSceneNode();
        if(node == nullptr)
        {
            return;
        }
        lifetime = node->GetLifetime();
        nextNode = node->GetRealNode();
        if(lifetime.expired() || !nextNode.valid())
        {
            return;
        }
    }

    // 旧业务对象可能已销毁，只通过 OSG 弱引用解除旧挂载。
    osg::ref_ptr<osg::Node> previousNode;
    if(m_sceneOsgNode.lock(previousNode))
    {
        DelNode(m_pGeoTransform.get(),previousNode.get());
    }

    m_pSceneNode = pNode;
    m_sceneNodeLifetime = lifetime;
    m_sceneOsgNode = nextNode.get();

    if(nextNode.valid())
    {
        AddNode(m_pGeoTransform.get(),nextNode.get());
    }
}

void CMapLocation::UpdateMapNode()
{
    ImplMapSceneNode<IMapLocation>::UpdateMapNode();
    m_bRecalculateMatrix = true;
}

void CMapLocation::CaptureFrameProperties()
{
    ImplMapSceneNode<IMapLocation>::CaptureFrameProperties();
    m_framePosChanged = m_bPosChanged;
    m_bPosChanged = false;
    if(m_framePosChanged)
    {
        m_frameGeoPos = m_stGeoPos;
    }
}

/// 位置、换图、地形及瓦片变化在本帧只计算一次。
void CMapLocation::ApplyMapFrameProperties()
{
    if(m_framePosChanged)
    {
        m_framePosChanged = false;
        m_pGeoPoint.set(IOsgMapSceneNode::s_pWGS84,
                       m_frameGeoPos.dX,m_frameGeoPos.dY,m_frameGeoPos.dZ,
                       osgEarth::ALTMODE_ABSOLUTE);
        m_bRecalculateMatrix = true;
    }
    if(m_bRecalculateMatrix)
    {
        m_bRecalculateMatrix = false;
        ReCalculatMatrix();
    }
}

/// 初始化节点
void CMapLocation::InitNode()
{
    ImplMapSceneNode<IMapLocation>::InitNode();
    m_pGeoTransform = new CMyMatrixTransform;
    ImplMapSceneNode<IMapLocation>::SetMapSceneNode(m_pGeoTransform.get());
}

/// 位置更改
void CMapLocation::PosChanged()
{
    m_bPosChanged = true;
    NodeChanged();
}

void CMapLocation::TerrainTypeChanged()
{
    ImplMapSceneNode<IMapLocation>::TerrainTypeChanged();
}

void CMapLocation::UpdateTrerrain()
{
    m_bRecalculateMatrix = true;
}

void CMapLocation::TileDataChanged(const osgEarth::TileKey& key)
{
    if(m_frameTerrainType != ABSOLUTE_TERRAIN && m_pGeoPoint.isValid() &&
       key.getExtent().contains(m_pGeoPoint.x(), m_pGeoPoint.y(),
                                IOsgMapSceneNode::s_pWGS84.get()))
    {
        m_bRecalculateMatrix = true;
    }
}

osg::Node::NodeMask CMapLocation::VisibleNodeMask() const
{
    return m_bCoordinatesValid ?
                ImplMapSceneNode<IMapLocation>::VisibleNodeMask() : 0;
}

///重新计算矩阵
void CMapLocation::ReCalculatMatrix()
{
    const auto state = ReadMapState(m_pSceneGraph->GetMap());
    m_bCoordinatesValid = false;
    UpdateNodeMask();
    if(!m_pGeoTransform.valid() || !state.node.valid() || !state.srs.valid() ||
       !m_pGeoPoint.isValid() || !std::isfinite(m_pGeoPoint.x()) ||
       !std::isfinite(m_pGeoPoint.y()) || !std::isfinite(m_pGeoPoint.z()) ||
       m_pGeoPoint.y() < -90.0 || m_pGeoPoint.y() > 90.0)
    {
        return;
    }

    osgEarth::GeoPoint source = m_pGeoPoint;
    if(m_frameTerrainType != ABSOLUTE_TERRAIN)
    {
        double height = 0.0;
        if(state.terrain.valid())
        {
            double terrainHeight = 0.0;
            if(state.terrain->getHeight(IOsgMapSceneNode::s_pWGS84.get(),
                                       source.x(), source.y(), &terrainHeight) &&
               std::isfinite(terrainHeight))
            {
                height = terrainHeight;
            }
        }
        source.z() = height + (m_frameTerrainType == RELATIVE_TERRAIN ? source.z() : 0.0);
    }

    osgEarth::GeoPoint point = source.transform(state.srs.get());
    osg::Matrixd local2world;
    if(!point.isValid() || !point.createLocalToWorld(local2world))
    {
        return;
    }
    for(int row = 0; row < 4; ++row)
    {
        for(int column = 0; column < 4; ++column)
        {
            if(!std::isfinite(local2world(row, column)))
            {
                return;
            }
        }
    }
    m_pGeoTransform->setMatrix(local2world);
    m_bCoordinatesValid = true;
    UpdateNodeMask();
}

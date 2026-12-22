#ifndef CMAPLOCATION_H
#define CMAPLOCATION_H
#include <osgEarth/Horizon>
#include <osgEarth/GeoPositionNode>
#include <Plot/Map/IMapLocation.h>
#include <Inner/ImplMapSceneNode.hpp>
#include <Inner/OsgExtern/MyMatrixTransform.h>
class CMapLocation:public ImplMapSceneNode<IMapLocation>
{
public:
    CONSTRUCTOR(CMapLocation,ImplMapSceneNode<IMapLocation>)

    ~CMapLocation() override;
    void PrepareForRemoval() override;

    /**
     * @brief
     * @param pNode
     */
    void SetSceneNode(ISceneNode* pNode);
    /**
     * @brief 更新地图节点
     * @param pMapNode
     */
    void UpdateMapNode();

protected:
    void CaptureFrameProperties() override;
    void ApplyMapFrameProperties() override;

    /**
     * @brief 初始化节点
     */
    void InitNode();

    /**
     * @brief 位置更改
     */
    void PosChanged();

    /**
     * @brief 贴地状态更改
     */
    void TerrainTypeChanged();

    void UpdateTrerrain() override;
    void TileDataChanged(const osgEarth::TileKey& key) override;
    osg::Node::NodeMask VisibleNodeMask() const override;

    /**
     * @brief 重新计算矩阵
     */
    void ReCalculatMatrix();

protected:
    osg::observer_ptr<osg::Node>             m_sceneOsgNode;
    bool                                   m_bCoordinatesValid{false};
    bool                                   m_bPosChanged{false};
    bool                                   m_framePosChanged{false};
    bool                                   m_bRecalculateMatrix{false};
    ScenePos                               m_frameGeoPos{};
    osgEarth::GeoPoint                     m_pGeoPoint;
    osg::observer_ptr<CMyMatrixTransform>  m_pGeoTransform;
};

#endif // CMAPLOCATION_H

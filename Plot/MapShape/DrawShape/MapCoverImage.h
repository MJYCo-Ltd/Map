#ifndef CSCENECOVER_H
#define CSCENECOVER_H
#include <osgEarth/DrapeableNode>
#include <osgEarth/ImageOverlay>
#include <Plot/Map/IMapCoverImage.h>
#include <Inner/ImplMapSceneNode.hpp>

class CMapCoverImage:public ImplMapSceneNode<IMapCoverImage>
{
public:
    CONSTRUCTOR(CMapCoverImage,ImplMapSceneNode<IMapCoverImage>)

    /**
     * @brief 更新地图节点
     * @param pMapNode
     */
    void UpdateMapNode();

    /**
     * @brief 初始化节点
     */
    void InitNode();


    /**
     * @brief 获取覆盖范围
     * @return
     */
    virtual void SetCoverInfo(const CoverInfo&);

    /**
     * @brief 设置测点信息
     */
    void SetCeDian(const std::vector<CeDian>&);

    /**
     * @brief 初始化样式
     */
    void InitStyle();

    /**
     * @brief 设置最小颜色
     */
    void SetMinValueColor(const SceneColor&);

    /**
     * @brief 设置最大值颜色
     */
    void SetMaxValueColor(const SceneColor&);

    void SetBound(const ScenePos&,const ScenePos&,const std::string&);

protected:
    void CaptureFrameProperties() override;
    void ApplyMapFrameProperties() override;
    void UpdateTrerrain() override;
    void TileDataChanged(const osgEarth::TileKey&) override;

private:
    void ApplyCoverInfo(const CoverInfo&);
    void ApplyCeDian(const std::vector<CeDian>&);
    void ApplyBound(const ScenePos&,const ScenePos&,const std::string&);

    bool m_bImageBoundsValid{false};
    // 请求由属性锁保护；帧副本及 OSG 对象仅由帧线程使用。
    bool m_bCoverChanged{false};
    bool m_frameCoverChanged{false};
    bool m_bColorsChanged{false};
    bool m_bMinColorSet{false};
    bool m_bMaxColorSet{false};
    bool m_frameMinColorSet{false};
    bool m_frameMaxColorSet{false};
    bool m_bBoundChanged{false};
    bool m_frameBoundChanged{false};
    std::vector<std::vector<CeDian>> m_pendingCedian;
    std::vector<std::vector<CeDian>> m_frameCedian;
    CoverInfo      m_rCoverInfo{}; /// 覆盖信息
    CoverInfo      m_frameCoverInfo{};
    SceneColor     m_stMinColor{};
    SceneColor     m_stMaxColor{};
    SceneColor     m_frameMinColor{};
    SceneColor     m_frameMaxColor{};
    ScenePos       m_requestedLeftUp{};
    ScenePos       m_requestedRightDown{};
    ScenePos       m_frameLeftUp{};
    ScenePos       m_frameRightDown{};
    std::string    m_requestedImagePath;
    std::string    m_frameImagePath;
    osg::ref_ptr<osgEarth::DrapeableNode> m_pDrapeableNode;
    osg::ref_ptr<osgEarth::ImageOverlay> m_pImage;
    osg::ref_ptr<osg::Geometry> m_pCoverage;
    osg::observer_ptr<osg::Group> m_pCoverRoot;
};

#endif // CSCENECOVER_H

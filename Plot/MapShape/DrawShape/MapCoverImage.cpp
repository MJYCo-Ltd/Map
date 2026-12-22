#include <osg/ShadeModel>
#include <osgEarth/PlaceNode>
#include <ISceneCore.h>
#include <Inner/ILoadResource.h>
#include <Inner/OsgExtern/Grid2TriangleStrip.h>
#include "MapCoverImage.h"
#include <cmath>


void CMapCoverImage::UpdateMapNode()
{
    ImplMapSceneNode<IMapCoverImage>::UpdateMapNode();
    const auto state = ReadMapState(m_pSceneGraph->GetMap());
    if(m_pImage.valid())
    {
        m_pImage->setMapNode(state.node.get());
        m_pImage->setNodeMask(state.node.valid() && m_bImageBoundsValid ? ~0u : 0u);
    }
    // 贴地和几何统一在本次帧更新的 UpdateTrerrain 中处理。
    if(m_pCoverage.valid())
    {
        m_pCoverage->setNodeMask(0);
    }
}

void CMapCoverImage::UpdateTrerrain()
{
    const auto state = ReadMapState(m_pSceneGraph->GetMap());
    if(m_pDrapeableNode.valid())
    {
        m_pDrapeableNode->setDrapingEnabled(state.Is3D() &&
                                          m_frameTerrainType == CLOSE_TERRAIN);
    }
    m_frameCoverChanged = true;
}

void CMapCoverImage::TileDataChanged(const osgEarth::TileKey&)
{
    if(m_frameTerrainType == RELATIVE_TERRAIN)
    {
        m_frameCoverChanged = true;
    }
}

void CMapCoverImage::CaptureFrameProperties()
{
    ImplMapSceneNode<IMapCoverImage>::CaptureFrameProperties();
    if(m_bCoverChanged)
    {
        m_frameCoverInfo = std::move(m_rCoverInfo);
        m_bCoverChanged = false;
        m_frameCoverChanged = true;
    }
    if(m_bColorsChanged)
    {
        m_frameMinColor = m_stMinColor;
        m_frameMaxColor = m_stMaxColor;
        m_frameMinColorSet = m_bMinColorSet;
        m_frameMaxColorSet = m_bMaxColorSet;
        m_bColorsChanged = false;
        // 端点变化复用当前覆盖数据，不重复拷贝网格。
        m_frameCoverChanged = true;
    }
    m_frameCedian.swap(m_pendingCedian);
    m_frameBoundChanged = m_bBoundChanged;
    m_bBoundChanged = false;
    if(m_frameBoundChanged)
    {
        m_frameLeftUp = m_requestedLeftUp;
        m_frameRightDown = m_requestedRightDown;
        m_frameImagePath = m_requestedImagePath;
    }
}

void CMapCoverImage::ApplyMapFrameProperties()
{
    if(m_frameBoundChanged)
    {
        m_frameBoundChanged = false;
        ApplyBound(m_frameLeftUp,m_frameRightDown,m_frameImagePath);
    }
    if(m_frameCoverChanged)
    {
        m_frameCoverChanged = false;
        ApplyCoverInfo(m_frameCoverInfo);
    }
    for(const auto& points : m_frameCedian)
    {
        ApplyCeDian(points);
    }
    m_frameCedian.clear();
}

void CMapCoverImage::InitNode()
{
    ImplMapSceneNode<IMapCoverImage>::InitNode();
    InitStyle();

    m_pCoverRoot = new osg::Group;
    m_pDrapeableNode = new osgEarth::DrapeableNode;
    m_pCoverRoot->addChild(m_pDrapeableNode);
    SetMapSceneNode(m_pCoverRoot.get());
}

/// 设置覆盖信息
void CMapCoverImage::SetCoverInfo(const CoverInfo & rstCoverInfo)
{
    std::lock_guard<std::mutex> lock(m_propertyMutex);
    m_rCoverInfo = rstCoverInfo;
    m_bCoverChanged = true;
    NodeChanged();
}

void CMapCoverImage::ApplyCoverInfo(const CoverInfo & rstCoverInfo)
{
    if(m_pCoverage.valid())
    {
        /// 去掉之前的数据
        m_pCoverage->setNodeMask(0);
        DelNode(m_pDrapeableNode,m_pCoverage);
        m_pCoverage = nullptr;
    }

    const auto state = ReadMapState(m_pSceneGraph->GetMap());
    if(!m_pDrapeableNode.valid() || !state.node.valid() || !state.srs.valid() ||
       !IOsgMapSceneNode::s_pWGS84.valid() ||
       rstCoverInfo.nXNum < 2 || rstCoverInfo.nYNum < 2 ||
       static_cast<size_t>(rstCoverInfo.nXNum) >
           rstCoverInfo.vPosInfo.size() / static_cast<size_t>(rstCoverInfo.nYNum) ||
       static_cast<size_t>(rstCoverInfo.nXNum) *
           static_cast<size_t>(rstCoverInfo.nYNum) != rstCoverInfo.vPosInfo.size())
    {
        return;
    }

    CGrid2TriangleStrip m_Grid2TriangleStrip(rstCoverInfo.nXNum,rstCoverInfo.nYNum);

    /// 顶点数组
    osg::ref_ptr<osg::Vec3Array> pArray = new osg::Vec3Array;
    pArray->resize(rstCoverInfo.vPosInfo.size());

    /// 构建颜色数组
    osg::ref_ptr<osg::Vec4dArray> pColorArray = new osg::Vec4dArray;
    pColorArray->resize(rstCoverInfo.vPosInfo.size());


    double dValue,dX;
    double dStep1(1.0),dStep2(2.0),dStep3(3.0);

    const bool useEndpointColors = (m_frameMinColorSet || m_frameMaxColorSet) &&
            std::isfinite(rstCoverInfo.dMin) && std::isfinite(rstCoverInfo.dMax) &&
            rstCoverInfo.dMax > rstCoverInfo.dMin;
    const SceneColor minColor = m_frameMinColorSet ? m_frameMinColor :
                SceneColor(0.5215686f,0.2039f,0.3333f,0.9f);
    const SceneColor maxColor = m_frameMaxColorSet ? m_frameMaxColor :
                SceneColor(0.168626f,0.06666f,0.66667f,0.9f);

    /// 计算地球节点位置

    const osgEarth::SpatialReference* pSpatial = IOsgMapSceneNode::s_pWGS84.get();

    osg::Vec3d vIn(120,24.0,0);
    osg::Vec3d vOut(vIn);

    /// 设置
    for(int nIndex = 0; nIndex < rstCoverInfo.vPosInfo.size(); ++nIndex)
    {
        vIn.x() = rstCoverInfo.vPosInfo[nIndex].dX;
        vIn.y() = rstCoverInfo.vPosInfo[nIndex].dY;
        vIn.z() = 0.0;
        if(!std::isfinite(vIn.x()) || !std::isfinite(vIn.y()) ||
           vIn.y() < -90.0 || vIn.y() > 90.0 ||
           !std::isfinite(rstCoverInfo.vPosInfo[nIndex].dValue))
        {
            return;
        }

        if(state.Is3D() && m_frameTerrainType == RELATIVE_TERRAIN && state.terrain.valid())
        {
            double height = 0.0;
            if(state.terrain->getHeight(pSpatial, vIn.x(), vIn.y(), &height) &&
               std::isfinite(height))
            {
                vIn.z() = height;
            }
        }

        if (vIn.x() < 107 || vIn.x() > 122 || vIn.y()<24 || vIn.y() > 30.5) pColorArray->at(nIndex).a()=0.;
        else pColorArray->at(nIndex).a() = 0.9;

        osg::Vec3d projected;
        if(!pSpatial->transform(vIn, state.srs.get(), projected))
        {
            return;
        }
        vOut = projected;
        if(state.Is3D() && !state.srs->transformToWorld(projected, vOut))
        {
            return;
        }
        if(!std::isfinite(vOut.x()) || !std::isfinite(vOut.y()) ||
           !std::isfinite(vOut.z()))
        {
            return;
        }

        pArray->at(nIndex) = vOut;

        dValue = rstCoverInfo.vPosInfo[nIndex].dValue;
        if(useEndpointColors)
        {
            double fraction = 0.0;
            if(dValue >= rstCoverInfo.dMax)
            {
                fraction = 1.0;
            }
            else if(dValue > rstCoverInfo.dMin)
            {
                const double range = rstCoverInfo.dMax - rstCoverInfo.dMin;
                // 极大有限端点的差可能溢出，缩放后仍按同一比例插值。
                fraction = std::isfinite(range) ?
                            (dValue - rstCoverInfo.dMin) / range :
                            (dValue * 0.5 - rstCoverInfo.dMin * 0.5) /
                            (rstCoverInfo.dMax * 0.5 - rstCoverInfo.dMin * 0.5);
                if(fraction < 0.0) fraction = 0.0;
                else if(fraction > 1.0) fraction = 1.0;
            }
            auto& color = pColorArray->at(nIndex);
            color.r() = (1.0 - fraction) * minColor.fR + fraction * maxColor.fR;
            color.g() = (1.0 - fraction) * minColor.fG + fraction * maxColor.fG;
            color.b() = (1.0 - fraction) * minColor.fB + fraction * maxColor.fB;
            // 保留原地理范围外的透明裁剪。
            if(color.a() != 0.0)
            {
                color.a() = (1.0 - fraction) * minColor.fA + fraction * maxColor.fA;
            }
            continue;
        }
        if(dValue <0 ) dValue = 0;
        else if(dValue > 4) dValue = 4;


        if(dStep1 > dValue)
        {
            dX = dValue;
            pColorArray->at(nIndex).r() = dX*0.4549  + 0.5215686;
            pColorArray->at(nIndex).g() = dX*-0.18429+ 0.2039;
            pColorArray->at(nIndex).b() = dX*-0.2823 + 0.3333;
        }
        else if(dStep2 > dValue)
        {
            dX = (dValue - dStep1);
            pColorArray->at(nIndex).r() = dX*-0.427471 + 0.976471;
            pColorArray->at(nIndex).g() = dX*0.96469   + 0.01961;
            pColorArray->at(nIndex).b() = dX*0.42353   + 0.05098;
        }
        else if(dStep3 > dValue)
        {
            dX = (dValue - dStep2);
            pColorArray->at(nIndex).r() = dX*-0.52155 + 0.549;
            pColorArray->at(nIndex).g() = dX*-0.49019 + 0.9843;
            pColorArray->at(nIndex).b() = dX*0.52549  + 0.47451;
        }
        else
        {
            dX = (dValue - dStep3);
            pColorArray->at(nIndex).r() = dX*0.141176 + 0.02745;
            pColorArray->at(nIndex).g() = dX*-0.42745 + 0.49411;
            pColorArray->at(nIndex).b() = dX*-0.33333 + 1.;
        }

    }

    m_pCoverage = new osg::Geometry;
    osg::ShadeModel* pShadeModel = new osg::ShadeModel;
    m_pCoverage->getOrCreateStateSet()->setAttribute(pShadeModel,osg::StateAttribute::ON);
    m_pCoverage->getOrCreateStateSet()->setMode(GL_BLEND,osg::StateAttribute::ON);

    /// 设置定点数组
    m_pCoverage->setVertexArray(pArray.get());
    /// 设置颜色数组
    m_pCoverage->setColorArray(pColorArray,osg::Array::BIND_PER_VERTEX);

    const osg::MixinVector<osg::VectorGLuint>& rIndex = m_Grid2TriangleStrip.GetIndex();
    /// 添加绘制体
    for(int nIndex=0; nIndex < rIndex.size(); ++nIndex)
    {
        if(!rIndex[nIndex].empty())
        {
            m_pCoverage->addPrimitiveSet(new osg::DrawElementsUInt(osg::PrimitiveSet::TRIANGLE_STRIP,rIndex[nIndex].size(),&rIndex[nIndex].front()));
        }
    }

    /// 增加显示
    AddNode(m_pDrapeableNode,m_pCoverage);
}

/// 设置测点信息
void CMapCoverImage::SetCeDian(const std::vector<CeDian> & vAllCedian)
{
    std::lock_guard<std::mutex> lock(m_propertyMutex);
    // 保留原接口逐次追加测点的行为，队列拥有数据副本。
    m_pendingCedian.push_back(vAllCedian);
    NodeChanged();
}

void CMapCoverImage::ApplyCeDian(const std::vector<CeDian> & vAllCedian)
{
    std::string sImagePath = "ico/test.png";
    auto pImage = m_pSceneGraph->ResouceLoader()->LoadImage(sImagePath);


    /// 遍历所有的测点信息
    for(auto one : vAllCedian)
    {
        auto pPlaceNode = new osgEarth::PlaceNode(osgEarth::GeoPoint(osgEarth::SpatialReference::get("wgs84"),one.dLon,one.dLat,10),
                                                  one.sName,osgEarth::Style(),pImage);
        AddNode(m_pCoverRoot.get(),pPlaceNode);
    }
}

/// 初始化样式
void CMapCoverImage::InitStyle()
{
//    m_pNodeStyle = new osgEarth::Style;
//    ImplMapShape<IMapCoverImage>::InitStyle(m_pNodeStyle);

//    m_pNodeStyle->getOrCreateSymbol<osgEarth::TextSymbol>()->encoding() = osgEarth::TextSymbol::ENCODING_UTF8;
//    m_pNodeStyle->getOrCreateSymbol<osgEarth::TextSymbol>()->alignment() = osgEarth::TextSymbol::ALIGN_LEFT_CENTER;
//    m_pNodeStyle->getOrCreateSymbol<osgEarth::TextSymbol>()->size() = 20;
//    std::string sFontPath = GetDataPath();
//    sFontPath += "fonts/msyh.ttf";
//    m_pNodeStyle->getOrCreateSymbol<osgEarth::TextSymbol>()->font() = sFontPath;
//    m_pNodeStyle->getOrCreateSymbol<osgEarth::TextSymbol>()->fill()->color() = osgEarth::Color::White;
//    m_pNodeStyle->getOrCreateSymbol<osgEarth::TextSymbol>()->halo()->color() = osgEarth::Color::Black;
//    m_pNodeStyle->getOrCreate<osgEarth::IconSymbol>()->declutter() = false;
//    m_pNodeStyle->getOrCreate<osgEarth::IconSymbol>()->alignment() = osgEarth::IconSymbol::ALIGN_RIGHT_CENTER;
}

/// 设置最小值颜色
void CMapCoverImage::SetMinValueColor(const SceneColor &rMinColor)
{
    if(!std::isfinite(rMinColor.fR) || !std::isfinite(rMinColor.fG) ||
       !std::isfinite(rMinColor.fB) || !std::isfinite(rMinColor.fA))
    {
        return;
    }
    std::lock_guard<std::mutex> lock(m_propertyMutex);
    m_stMinColor = rMinColor;
    m_bMinColorSet = true;
    m_bColorsChanged = true;
    NodeChanged();
}

/// 设置最大值颜色
void CMapCoverImage::SetMaxValueColor(const SceneColor &rMaxColor)
{
    if(!std::isfinite(rMaxColor.fR) || !std::isfinite(rMaxColor.fG) ||
       !std::isfinite(rMaxColor.fB) || !std::isfinite(rMaxColor.fA))
    {
        return;
    }
    std::lock_guard<std::mutex> lock(m_propertyMutex);
    m_stMaxColor = rMaxColor;
    m_bMaxColorSet = true;
    m_bColorsChanged = true;
    NodeChanged();
}
void CMapCoverImage::SetBound(const ScenePos &rLeftUp, const ScenePos &rRightDown, const std::string &sImagePath)
{
    std::lock_guard<std::mutex> lock(m_propertyMutex);
    m_requestedLeftUp = rLeftUp;
    m_requestedRightDown = rRightDown;
    m_requestedImagePath = sImagePath;
    m_bBoundChanged = true;
    NodeChanged();
}

void CMapCoverImage::ApplyBound(const ScenePos &rLeftUp, const ScenePos &rRightDown, const std::string &sImagePath)
{
    const auto state = ReadMapState(m_pSceneGraph->GetMap());
    if(!m_pImage.valid())
    {
        m_pImage= new osgEarth::ImageOverlay(osgEarth::Config(),0);
        m_pImage->setDynamic(true);
        AddNode(m_pCoverRoot.get(),m_pImage);
    }

    m_pImage->setMapNode(state.node.get());
    m_pImage->setNodeMask(0);
    if(!std::isfinite(rLeftUp.dX) || !std::isfinite(rLeftUp.dY) ||
       !std::isfinite(rRightDown.dX) || !std::isfinite(rRightDown.dY) ||
       rLeftUp.dY < -90.0 || rLeftUp.dY > 90.0 ||
       rRightDown.dY < -90.0 || rRightDown.dY > 90.0)
    {
        m_bImageBoundsValid = false;
        return;
    }
    m_bImageBoundsValid = true;

    m_pImage->setCorners(osg::Vec2d(rLeftUp.dX,rRightDown.dY),osg::Vec2d(rRightDown.dX,rRightDown.dY),
                         osg::Vec2d(rLeftUp.dX,rLeftUp.dY),osg::Vec2d(rRightDown.dX,rLeftUp.dY));

    auto pImage =  m_pSceneGraph->ResouceLoader()->LoadImage(sImagePath,0,0,false);
    m_pImage->setImage(pImage);
    m_pImage->setDraped(true);
    m_pImage->setNodeMask(state.node.valid() ? ~0u : 0u);
}

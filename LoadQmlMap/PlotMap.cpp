#include <SceneGraph/ISceneGraph.h>
#include <Plot/Map/IMap.h>
#include <Plot/Map/IMapPoint.h>
#include <Plot/Map/IMapLine.h>
#include <Plot/Map/IMapLayer.h>
#include <Plot/Map/IMapPolygon.h>
#include <Plot/NodeCreate.h>
#include <Inner/IOsgSceneNode.h>

#include "PlotMap.h"

CPlotMap::CPlotMap()
{
}

void CPlotMap::SetSceneGraph(ISceneGraph *pSceneGraph)
{
    // 同地址且原绑定仍存活时复用，否则重新绑定调用方传入的有效场景。
    if(pSceneGraph == m_pSceneGraph && m_pMap != nullptr &&
            !m_mapLifetime.expired())
    {
        PlotLine();
        return;
    }
    ClearLayer();
    m_pSceneGraph = pSceneGraph;
    m_pMap = nullptr;
    m_pPlot = nullptr;
    m_mapLifetime.reset();
    m_pLayer = nullptr;
    m_layerLifetime.reset();
    if(pSceneGraph != nullptr)
    {
        auto map = pSceneGraph->GetMap();
        auto osgNode = map ? map->AsOsgSceneNode() : nullptr;
        if(osgNode != nullptr && !osgNode->GetLifetime().expired())
        {
            m_pMap = map;
            m_pPlot = pSceneGraph->GetPlot();
            m_mapLifetime = osgNode->GetLifetime();
        }
    }
    PlotLine();
}

void CPlotMap::PlotLine()
{
    if(m_mapLifetime.expired())
        return;
    auto map = m_pMap;
    auto plot = m_pPlot;
    if(!map || !plot)
        return;
    auto pPoint = PlotCreate::Node<IMapPoint>(plot,"IMapPoint");
    auto pLine = PlotCreate::Node<IMapLine>(plot,"IMapLine");
    auto pPolygon = PlotCreate::Node<IMapPolygon>(plot,"IMapPolygon");
    if(!pPoint && !pLine && !pPolygon)
        return;
    if(m_layerLifetime.expired())
    {
        // 原实例的登记不能带入同名替换层。
        m_drawnNodes.clear();
        m_pLayer = nullptr;
        m_layerLifetime.reset();
        auto pLayer = map->CreateLayer("test");
        if(!pLayer)
            return;
        m_pLayer = pLayer;
        m_layerLifetime = pLayer->GetLifetime();
    }
    auto pLayer = m_pLayer;
    const auto mapLifetime = m_mapLifetime;
    const auto layerLifetime = m_layerLifetime;
    const auto revision = m_drawRevision;
    // 添加可能触发重入；回调返回后先确认原绑定仍然有效。
    const auto addNode = [this,pLayer,mapLifetime,layerLifetime,revision]
            (IMapSceneNode* node)
    {
        if(revision != m_drawRevision ||
                mapLifetime.expired() || layerLifetime.expired())
            return false;
        const auto lifetime = node->AsOsgSceneNode()->GetLifetime();
        const auto added = pLayer->AddSceneNode(node);
        if(revision != m_drawRevision ||
                mapLifetime.expired() || layerLifetime.expired())
            return false;
        if(added != 0 && !lifetime.expired())
        {
            m_drawnNodes.push_back({node,lifetime});
        }
        return true;
    };
    /// 绘制人
    ScenePos pos;

    /// 绘制点
    pos.dX = 121;
    pos.dY = 25;
    pos.dZ = 1000;
    SceneColor color;
    color.fG = .0f;
    color.fB = .0f;
    if(pPoint)
    {
        pPoint->GetDrawPoint()->AddPoint(0,pos);
        pPoint->GetDrawPoint()->SetColor(color);
        pPoint->GetDrawPoint()->SetPointSize(5.0f);
        pPoint->SetTerrainType(pPoint->RELATIVE_TERRAIN);
        if(!addNode(pPoint))
            return;
    }

    /// 绘制线
    if(pLine)
    {
        pLine->GetDrawLine()->AddPoint(0,pos);
        pos.dX = 122;
        pos.dY = 26;
        pLine->GetDrawLine()->AddPoint(0,pos);
        pos.dX = 123;
        pos.dY = 27;
        pLine->GetDrawLine()->AddPoint(0,pos);
        pLine->GetDrawLine()->SetColor(color);
        pLine->GetDrawLine()->SetLineWidth(10.f);
        if(!addNode(pLine))
            return;
    }

    /// 绘制区域
    if(pPolygon)
    {
        pos.dX = 123;
        pos.dY = 27;
        pPolygon->GetDrawPolygon()->AddPoint(0,pos);
        pos.dX = 123;
        pos.dY = 26;
        pPolygon->GetDrawPolygon()->AddPoint(1,pos);
        pos.dX = 121;
        pos.dY = 26.5;
        pPolygon->GetDrawPolygon()->AddPoint(2,pos);
        pPolygon->GetDrawPolygon()->SetColor(color);
        if(!addNode(pPolygon))
            return;
    }
}

void CPlotMap::ClearLayer()
{
    // 只移除本对象添加且仍存活的节点，不按名称清空或删除图层。
    // 原图层销毁后弱身份失效，同名替换实例不会受到影响。
    const auto revision = ++m_drawRevision;
    const auto mapLifetime = m_mapLifetime;
    const auto layerLifetime = m_layerLifetime;
    auto pLayer = m_pLayer;
    std::vector<DrawnNode> nodes;
    nodes.swap(m_drawnNodes);
    for(const auto& one : nodes)
    {
        // 每次回调后重查，避免图层销毁或切换后继续访问旧实例。
        if(revision != m_drawRevision ||
                mapLifetime.expired() || layerLifetime.expired())
            break;
        if(!one.lifetime.expired())
        {
            pLayer->RemoveSceneNode(one.node);
        }
    }
}

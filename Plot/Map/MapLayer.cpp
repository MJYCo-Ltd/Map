#include <Plot/Map/IMapSceneNode.h>
#include <SceneGraph/ISceneGraph.h>
#include <Inner/IRender.h>
#include <Inner/OsgExtern/OsgExtern.h>
#include <Inner/OsgExtern/IOsgMapSceneNode.h>
#include <Inner/IOsgSceneNode.h>
#include "MapModelLayer.h"

#include "MapLayer.h"

/// 标绘图层
CMapLayer::CMapLayer(const std::string &sLayerName, ISceneGraph *pSceneGraph):
    m_pSceneGraph(pSceneGraph),
    m_sLayerName(sLayerName)
{
    m_pModelLayer = new CMapModelLayer(m_pSceneGraph);
    // 图层由 CMap 显式退役，初始无地图时也不能被定时回收。
    m_pModelLayer->SetCanDelete(false);
    m_pModelLayer->Init();
    m_pModelLayer->setName(m_sLayerName);
}

/// 析构
CMapLayer::~CMapLayer()
{
    // 所有者须在 PrepareForRemoval 成功后释放图层。
    CMapLayer::PrepareForRemoval();
}

bool CMapLayer::PrepareForRemoval()
{
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    if(!m_pModelLayer->Retire())
    {
        return false;
    }
    InvalidateLifetime();
    // 先撤销全部挂接凭证，帧请求不延长图层或业务节点的寿命。
    m_mapID2Node.clear();
    // 模型组按业务对象的存活标记解除关联，避免访问已释放的外部节点。
    m_pModelLayer->PrepareForRemoval();
    return true;
}

/// 添加到图层上
unsigned int CMapLayer::AddSceneNode(IMapSceneNode *pSceneNode)
{
    if(pSceneNode == nullptr)
    {
        return 0;
    }
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    if(GetLifetime().expired() ||
       pSceneNode->GetBoundSceneGraph() != m_pSceneGraph)
    {
        return 0;
    }
    for(auto find = m_mapID2Node.begin();
        m_mapID2Node.end() != find; ++find)
    {
        if(pSceneNode == find->second->node)
        {
            if(!find->second->lifetime.expired())
            {
                return(find->first);
            }
            // 地址被复用时，旧挂接凭证不可用于新对象。
            m_mapID2Node.erase(find);
            break;
        }
    }

    auto osgNode = pSceneNode->AsOsgSceneNode();
    if(osgNode == nullptr || osgNode->GetRealNode() == nullptr)
    {
        return 0;
    }
    auto lifetime = osgNode->GetLifetime();
    if(lifetime.expired())
    {
        return 0;
    }

    // 挂载成功后才登记，失败时不保留节点指针或消耗 ID。
    if(!m_pModelLayer->AddSceneNode(pSceneNode))
    {
        return 0;
    }
    auto attachment = std::make_shared<SceneNodeAttachment>();
    attachment->node = pSceneNode;
    attachment->lifetime = lifetime;
    m_mapID2Node[++m_unID] = attachment;
    auto mapNode = dynamic_cast<IOsgMapSceneNode*>(pSceneNode);
    if(mapNode != nullptr)
    {
        mapNode->RequestMapUpdate(attachment);
    }

    return(m_unID);
}

/// 移除节点
void CMapLayer::RemoveSceneNode(IMapSceneNode *pSceneNode)
{
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    for(auto find = m_mapID2Node.begin();
        m_mapID2Node.end() != find; ++find)
    {
        if(pSceneNode == find->second->node)
        {
            auto lifetime = find->second->lifetime;
            m_mapID2Node.erase(find);
            if(!lifetime.expired())
            {
                /// 从场景中移除
                RemoveNode(pSceneNode);
            }
            return;
        }
    }
}

/// 清空所有节点
void CMapLayer::Clear()
{
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    for(auto find = m_mapID2Node.begin();
        m_mapID2Node.end() != find;)
    {
        auto node = find->second->node;
        auto lifetime = find->second->lifetime;
        find = m_mapID2Node.erase(find);
        if(!lifetime.expired())
        {
            /// 从场景中移除
            RemoveNode(node);
        }
    }
}

/// 设置是否可见
void CMapLayer::SetVisible(bool bVisible)
{
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    if(GetLifetime().expired() || bVisible == m_bVisible)
    {
        return;
    }
    m_bVisible = bVisible;
    m_visibilityDirty = true;
}

void CMapLayer::ToggleVisible()
{
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    if(!GetLifetime().expired())
    {
        m_bVisible = !m_bVisible;
        m_visibilityDirty = true;
    }
}

void CMapLayer::ApplyVisibility()
{
    osg::ref_ptr<CMapModelLayer> model;
    bool visible = true;
    {
        std::lock_guard<std::recursive_mutex> lock(m_mutex);
        if(GetLifetime().expired() || !m_visibilityDirty)
        {
            return;
        }
        visible = m_bVisible;
        model = m_pModelLayer;
        m_visibilityDirty = false;
    }
    // SDK 回调可删除业务层；调用之后不再访问 this。
    if(model->getVisible() != visible)
    {
        model->setVisible(visible);
    }
}


/// 更新地图
void CMapLayer::UpdateMapNode()
{
    std::weak_ptr<void> lifetime;
    std::map<unsigned int,std::shared_ptr<SceneNodeAttachment>> attachments;
    {
        std::lock_guard<std::recursive_mutex> lock(m_mutex);
        lifetime = GetLifetime();
        attachments = m_mapID2Node;
    }
    for(const auto& one : attachments)
    {
        if(lifetime.expired())
        {
            break;
        }
        if(one.second->lifetime.expired())
        {
            continue;
        }
        auto node = dynamic_cast<IOsgMapSceneNode*>(one.second->node);
        if(node != nullptr)
        {
            node->UpdateMapNode();
        }
    }
}

void CMapLayer::SetRenderOrder(int nOrder)
{
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    m_pModelLayer->getGroup()->getOrCreateStateSet()->setRenderBinDetails(nOrder,"RenderBin");
}

/// 删除节点
void CMapLayer::RemoveNode(IMapSceneNode *pSceneNode)
{
    /// 从场景中移除
   m_pModelLayer->RemoveSceneNode(pSceneNode);
}

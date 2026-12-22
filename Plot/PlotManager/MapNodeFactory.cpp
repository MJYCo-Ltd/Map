#include <algorithm>
#include <osg/Notify>
#include <QThread>
#include <vector>

#include <ISceneCore.h>
#include <SceneGraph/ISceneGraph.h>
#include <SceneGraph/ISceneNode.h>
#include <Plot/SceneShape/ICommonSceneNode.h>
#include <Inner/OsgExtern/OsgExtern.h>
#include <Inner/IRender.h>
#include <Inner/ILoadResource.h>
#include <Inner/IOsgSceneNode.h>
#include "MapNodeFactory.h"

CMapNodeFactory::CMapNodeFactory(ISceneGraph *pSceneGraph):
    m_pSceneGraph(pSceneGraph)
{
}

/// 析构模型工厂
CMapNodeFactory::~CMapNodeFactory()
{
    Q_ASSERT(QThread::currentThread() == thread());
    m_bClosing = true;
    if(m_nTimerID != -1)
    {
        killTimer(m_nTimerID);
        m_nTimerID = -1;
    }

    std::vector<CanDeleteNode> nodes;
    {
        std::lock_guard<std::mutex> lock(m_nodesMutex);
        // 关闭方必须先停止渲染和其他查找调用。
        if(m_activeFinds != 0)
        {
            qFatal("CMapNodeFactory destroyed during FindNodeByID");
        }
        for(auto& one : m_allCreateNode)
        {
            one.bRetiring = true;
            nodes.push_back(one);
        }
    }

    // 分阶段释放，保证关联清理时其他业务节点仍然存在。
    for(const auto& node : nodes)
    {
        auto call = dynamic_cast<RenderCall*>(node.pSceneNode);
        if(call != nullptr && !call->Retire())
        {
            qFatal("CMapNodeFactory destroyed before render callbacks stopped");
        }
    }
    for(const auto& node : nodes)
    {
        if(node.pOsgNode != nullptr)
        {
            node.pOsgNode->PrepareForRemoval();
        }
    }
    for(const auto& node : nodes)
    {
        delete node.pSceneNode;
    }
    m_nodeIndex.clear();
    m_allCreateNode.clear();
}

/// 创建一个节点
ISceneNode *CMapNodeFactory::CreateSceneNode(const std::string& sInterface)
{
    if(QThread::currentThread() != thread() || m_bClosing)
    {
        return nullptr;
    }

    const auto create = m_plugins.Resolve(sInterface,"CreateNode");
    if(create == nullptr)
    {
        return nullptr;
    }

    // 插件须返回转交所有权的新实例，借用对象不会交给调用方。
    ISceneNode* pNode = create(m_pSceneGraph,sInterface);
    return InsertNode(pNode) ? pNode : nullptr;
}

/// 删除没用的节点
void CMapNodeFactory::DeleteNoUseSceneNode()
{
    if(QThread::currentThread() != thread())
    {
        // 上下文销毁后，尚未执行的回收请求由 Qt 自动取消。
        QMetaObject::invokeMethod(this,[this]()
        {
            DeleteNoUseSceneNode();
        },Qt::QueuedConnection);
        return;
    }
    if(m_bClosing || m_bCollecting)
    {
        return;
    }
    m_bCollecting = true;

    // 保留登记顺序和稳定迭代器，重入登记的新节点留到下一次检查。
    std::vector<std::list<CanDeleteNode>::iterator> nodes;
    {
        std::lock_guard<std::mutex> lock(m_nodesMutex);
        for(auto it = m_allCreateNode.begin();it != m_allCreateNode.end();++it)
        {
            if(it->bReady)
            {
                nodes.push_back(it);
            }
        }
    }
    for(auto one : nodes)
    {
        auto osgNode = one->pOsgNode;
        if(!one->bRetiring)
        {
            // 第五次仍须复查，重新挂载或禁止删除会撤销闲置计数。
            if(!osgNode->CanDelete())
            {
                one->nTimes = 0;
                continue;
            }
            if(one->nTimes < 4)
            {
                ++one->nTimes;
                continue;
            }
            {
                std::lock_guard<std::mutex> lock(m_nodesMutex);
                one->bRetiring = true;
            }
        }

        // 退役不可撤销；执行中的回调留到后续回收请求处理。
        auto call = dynamic_cast<RenderCall*>(one->pSceneNode);
        if(call != nullptr && !call->Retire())
        {
            continue;
        }
        {
            std::lock_guard<std::mutex> lock(m_nodesMutex);
            if(m_activeFinds != 0)
            {
                continue;
            }
        }

        if(osgNode != nullptr)
        {
            osgNode->PrepareForRemoval();
        }
        delete one->pSceneNode;
        {
            std::lock_guard<std::mutex> lock(m_nodesMutex);
            m_nodeIndex.erase(one->pSceneNode);
            m_allCreateNode.erase(one);
        }
    }
    m_pSceneGraph->ResouceLoader()->ClearNoUse();
    m_bCollecting = false;
}

/// 初始化工厂
void CMapNodeFactory::InitFactory()
{
    if(QThread::currentThread() != thread() || m_bClosing || m_nTimerID != -1)
    {
        return;
    }

    m_plugins.Register("Plot","NodeFactory.dll");

    m_nTimerID = startTimer(60000);
}

/// 插入场景节点
bool CMapNodeFactory::InsertNode(ISceneNode *pNode)
{
    if(QThread::currentThread() != thread() || m_bClosing || pNode == nullptr)
    {
        return false;
    }
    // 外场景对象的所有权不属于本工厂，必须先拒绝，不能销毁。
    if(pNode->GetBoundSceneGraph() != m_pSceneGraph)
    {
        return false;
    }
    std::list<CanDeleteNode>::iterator record;
    {
        std::lock_guard<std::mutex> lock(m_nodesMutex);
        // 初始化和退役期间保留索引，重复登记不转移所有权。
        if(m_nodeIndex.find(pNode) != m_nodeIndex.end())
        {
            return false;
        }
        CanDeleteNode entry;
        entry.pSceneNode = pNode;
        auto it = m_allCreateNode.insert(m_allCreateNode.end(),entry);
        m_nodeIndex.emplace(pNode,it);
        record = it;
    }
    // 先登记避免初始化重入造成重复所有权，初始化完成后才允许查找。
    auto osgNode = pNode->AsOsgSceneNode();
    // 多重继承接口必须属于同一完整对象，不能初始化或清理别人的接口。
    if(osgNode != nullptr &&
            dynamic_cast<void*>(osgNode) == dynamic_cast<void*>(pNode))
    {
        record->pOsgNode = osgNode;
        if(!osgNode->GetLifetime().expired())
        {
            osgNode->Init();
            if(pNode->GetBoundSceneGraph() == m_pSceneGraph &&
                    pNode->AsOsgSceneNode() == osgNode &&
                    !osgNode->GetLifetime().expired() &&
                    osgNode->IsOnOwnerThread() &&
                    osgNode->GetRealNode() != nullptr)
            {
                std::lock_guard<std::mutex> lock(m_nodesMutex);
                record->bReady = true;
                return true;
            }
        }
    }
    {
        std::lock_guard<std::mutex> lock(m_nodesMutex);
        record->bRetiring = true;
    }
    // 非法的本场景新实例也归工厂清理；执行中的回调须继续保活。
    auto call = dynamic_cast<RenderCall*>(pNode);
    if(call != nullptr && !call->Retire())
    {
        std::lock_guard<std::mutex> lock(m_nodesMutex);
        record->bReady = true;
        return false;
    }
    // 保留未就绪记录阻止清理回调重入登记或重复回收。
    if(record->pOsgNode != nullptr)
    {
        record->pOsgNode->PrepareForRemoval();
    }
    delete pNode;
    {
        std::lock_guard<std::mutex> lock(m_nodesMutex);
        m_nodeIndex.erase(pNode);
        m_allCreateNode.erase(record);
    }
    return false;
}

///根据模型ID获取模型
ISceneNode *CMapNodeFactory::FindNodeByID(unsigned int unPickID)
{
    // 渲染线程仍可查找；遍历期间延迟析构，不持锁调用节点接口。
    std::vector<ISceneNode*> nodes;
    {
        std::lock_guard<std::mutex> lock(m_nodesMutex);
        for(const auto& one : m_allCreateNode)
        {
            if(one.bReady && !one.bRetiring)
            {
                nodes.push_back(one.pSceneNode);
            }
        }
        ++m_activeFinds;
    }

    ISceneNode* result = nullptr;
    for(auto node : nodes)
    {
        if(node->GetBoundSceneGraph() != m_pSceneGraph)
        {
            continue;
        }
        auto common = node->AsCommonSceneNode();
        if(common != nullptr && common->MatchesPickID(unPickID))
        {
            result = node;
            break;
        }
    }
    {
        std::lock_guard<std::mutex> lock(m_nodesMutex);
        // 查找期间发生退役的节点也不能交还调用方。
        if(result != nullptr)
        {
            auto found = m_nodeIndex.find(result);
            if(found == m_nodeIndex.end() ||
                    !found->second->bReady || found->second->bRetiring)
            {
                result = nullptr;
            }
        }
        --m_activeFinds;
    }
    return result;
}

#include <QTimerEvent>
void CMapNodeFactory::timerEvent(QTimerEvent *event)
{
    if(event->timerId() == m_nTimerID)
    {
        DeleteNoUseSceneNode();
    }
}

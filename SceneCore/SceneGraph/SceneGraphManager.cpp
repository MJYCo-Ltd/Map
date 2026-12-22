#include <algorithm>
#include <QThread>
#include <SceneGraph/ISceneGroup.h>
#include "SceneGraphManager.h"
#include "QtSceneGraph.h"

CSceneGraphManager::CSceneGraphManager()
{
}

/// 释放所有的
CSceneGraphManager::~CSceneGraphManager()
{
    Q_ASSERT(QThread::currentThread() == thread());
    std::list<QtSceneGraph*> scenes;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_bClosing = true;
        scenes.swap(m_vSceneGraph);
    }
    for(auto one : scenes)
    {
        delete one;
    }
}

/// 初始化
ISceneGraph *CSceneGraphManager::CreateSceneGraph(ISceneGraph::SceneGraphType typeScene)
{
    if(QThread::currentThread() != thread() || m_bClosing)
    {
        return nullptr;
    }
    auto pSceneGraph = new QtSceneGraph(typeScene, this);
    if(!pSceneGraph->InitSceneGraph())
    {
        delete pSceneGraph;
        return nullptr;
    }
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_vSceneGraph.push_back(pSceneGraph);
    }

    return(pSceneGraph);
}

/// 获取绑定的场景图
ISceneGraph *CSceneGraphManager::FindSceneGraph(IWindow *pWindow)
{
    if(!pWindow || QThread::currentThread() != thread())
    {
        return nullptr;
    }
    std::lock_guard<std::mutex> lock(m_mutex);
    if(m_bClosing)
    {
        return nullptr;
    }
    for(auto one : m_vSceneGraph)
    {
        if(one->ContainWindow(pWindow))
        {
            return(one);
        }
    }

    return(nullptr);
}

ISceneGraph *CSceneGraphManager::FindSceneGraph(QQuickItem *pItem)
{
    if(!pItem || QThread::currentThread() != thread())
    {
        return nullptr;
    }
    std::lock_guard<std::mutex> lock(m_mutex);
    if(m_bClosing)
    {
        return nullptr;
    }
    for(auto one : m_vSceneGraph)
    {
        if(one->IsQuickItem(pItem))
        {
            return(one);
        }
    }

    return(nullptr);
}

/// 删除场景
bool CSceneGraphManager::DeleteSceneGraph(ISceneGraph *& rForDelete)
{
    QtSceneGraph* scene = nullptr;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        auto itor = find(m_vSceneGraph.begin(),m_vSceneGraph.end(),rForDelete);
        if(m_bClosing || itor == m_vSceneGraph.end())
        {
            return false;
        }
        scene = *itor;
        if(QThread::currentThread() != thread())
        {
            /// 旧场景销毁时撤销请求，避免命中复用同一地址的新场景。
            const bool queued = QMetaObject::invokeMethod(scene, [this, scene]()
            {
                ISceneGraph* target = scene;
                DeleteSceneGraph(target);
            }, Qt::QueuedConnection);
            if(!queued)
            {
                return false;
            }
            rForDelete = nullptr;
            return true;
        }
        m_vSceneGraph.erase(itor);
        rForDelete = nullptr;
    }

    delete scene;
    return true;
}

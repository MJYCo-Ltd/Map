#include <algorithm>
#include <QThread>
#include <QQuickItem>
#include <Qml/QtOsgItem.h>
#include <QCoreApplication>
#include <Inner/PluginLoader.h>

#include <ISceneCore.h>
#include <Inner/IOsgSceneNode.h>
#include <Inner/OsgExtern/IOsgMapSceneNode.h>
#include <SceneGraph/ISceneGroup.h>
#include <Plot/IPlot.h>
#include <Plot/Map/IMap.h>


#include "QtRender.h"
#include "QtViewPort.h"
#include "QtSceneGraph.h"
#include "SceneGraphManager.h"
#include "Window/QtWindow.h"
#include "ResourceLod.h"


QtSceneGraph::QtSceneGraph(SceneGraphType type, CSceneGraphManager* manager):
    ISceneGraph(type),
    m_pManager(manager),
    m_pRender(new QtRender),
    m_pThread(new QThread)
{
}

/// 析构函数
QtSceneGraph::~QtSceneGraph()
{
    Q_ASSERT(QThread::currentThread() == thread());
    /// 等待短时 Quick 使用结束后立即撤销访问权，随后不持绑定锁销毁。
    SetQuickItem(nullptr);
    m_bClosing = true;

    /// 先阻止新回调，再等待当前帧及 OSG 绘制线程真正退出。
    m_pRender->BeginClose();
    m_pRender->Execute([this]()
    {
        m_pRender->Release();
    });

    /// 停帧后先解除工具，避免工具继续引用即将释放的视口。
    if(m_pTool)
    {
        m_pTool->UnSelecteTool();
    }

    /// 视口持有的 HUD 在标绘工厂仍有效时解除。
    for(auto one : m_vOtherWindow)
    {
        one->ReleaseViewPoints();
    }
    if(m_pMainWindow)
    {
        m_pMainWindow->ReleaseViewPoints();
    }

    /// 地图析构仍会访问主窗口、渲染器和资源加载器。
    Relase();
    m_pRoot = nullptr;
    m_pMap = nullptr;

    for(auto one : m_vOtherWindow)
    {
        delete one;
    }
    m_vOtherWindow.clear();
    delete m_pMainWindow;
    m_pMainWindow = nullptr;
    delete m_pResourceLod;
    m_pResourceLod = nullptr;

    /// 在渲染线程释放查看器，再移回所有者线程同步销毁 QObject。
    QThread* ownerThread = thread();
    m_pRender->Execute([this, ownerThread]()
    {
        m_pRender->m_pendingViews.clear();
        m_pRender->m_viewPorts.clear();
        m_pRender->m_pOsgViewer = nullptr;
        m_pRender->moveToThread(ownerThread);
    });
    m_pThread->quit();
    m_pThread->wait();
    delete m_pRender;
    m_pRender = nullptr;
    delete m_pThread;
}

/// 创建新的窗口
IWindow *QtSceneGraph::CreateNewWindow()
{
    if(QThread::currentThread() != thread() || m_bClosing || m_pQuickItem)
    {
        return(nullptr);
    }

    auto newWindow = new QtWindow(this,m_pRender,m_pThread,1);
    newWindow->InitWindow();
    auto pViewPoint = static_cast<QtViewPort*>(newWindow->GetMainViewPoint());

    ///将主视图关联到渲染器
    m_pRender->AddView(pViewPoint);

    m_vOtherWindow.push_back(newWindow);

    return(newWindow);
}

/// 删除窗口
bool QtSceneGraph::DeleteWindow(IWindow *& rWindow)
{
    /// 返回值和引用参数仅在所有者线程完成实际删除后改变。
    if(QThread::currentThread() != thread() || m_bClosing)
    {
        return false;
    }

    ///只在子窗口中查找
    auto findResult = find(m_vOtherWindow.begin(),m_vOtherWindow.end(),rWindow);
    if(findResult != m_vOtherWindow.end())
    {
        auto window = *findResult;
        /// 析构可能重入查询，先撤销本场景的归属。
        m_vOtherWindow.erase(findResult);
        delete window;
        rWindow = nullptr;
        return(true);
    }

    return(false);
}

/// 是否包含某窗口
bool QtSceneGraph::ContainWindow(IWindow *pWindow) const
{
    if(!pWindow || QThread::currentThread() != thread() || m_bClosing)
    {
        return false;
    }
    if(pWindow == m_pMainWindow)
    {
        return(true);
    }


    for(auto one : m_vOtherWindow)
    {
        if(pWindow == one)
        {
            return(true);
        }
    }

    return(false);
}

/// 设置在qml下运行
void QtSceneGraph::SetQuickItem(QQuickItem* pQuickItem)
{
    if(QThread::currentThread() != thread() || m_bClosing ||
       (pQuickItem && pQuickItem->thread() != thread()))
    {
        return;
    }
    if(pQuickItem && m_pManager)
    {
        auto owner = m_pManager->FindSceneGraph(pQuickItem);
        if(owner && owner != this)
        {
            return;
        }
    }

    if(pQuickItem && m_pQuickItem.data() == pQuickItem)
    {
        return;
    }
    auto previous = m_quickBinding;
    auto previousItem = qobject_cast<QtOsgItem*>(m_pQuickItem.data());
    if(previous)
    {
        std::lock_guard<std::mutex> lock(previous->mutex);
        previous->scene = nullptr;
        previous->item = nullptr;
        previous->renderer = 0;
        previous->ready = false;
        previous->guiReady = false;
    }
    m_quickBinding.reset();
    if(previous && previousItem && previousItem->m_binding == previous)
    {
        previousItem->SetBinding(std::shared_ptr<QtQuickBinding>());
    }

    /// 保留普通 QQuickItem 的通用弱关联；仅 QtOsgItem 使用 Quick 访问状态。
    m_pQuickItem = pQuickItem;
    if(auto item = qobject_cast<QtOsgItem*>(pQuickItem))
    {
        m_quickBinding = std::make_shared<QtQuickBinding>();
        m_quickBinding->scene = this;
        m_quickBinding->item = item;
        item->SetBinding(m_quickBinding);
    }
}

bool QtSceneGraph::IsQuickItem(QQuickItem *pQuickItem) const
{
    if(!pQuickItem || QThread::currentThread() != thread() || m_bClosing)
    {
        return false;
    }
    return pQuickItem == m_pQuickItem.data();
}

bool QtSceneGraph::IsUnderQML() const
{
    if(QThread::currentThread() != thread() || m_bClosing)
    {
        return false;
    }
    return !m_pQuickItem.isNull();
}

ILoadResouce *QtSceneGraph::ResouceLoader() const
{
    return (m_pResourceLod);
}

IRender *QtSceneGraph::SceneGraphRender()
{
    return(m_pRender);
}

/// 渲染
void QtSceneGraph::Run()
{
    if(QThread::currentThread() != thread())
    {
        QMetaObject::invokeMethod(this, [this]() { Run(); }, Qt::QueuedConnection);
        return;
    }
    if(!m_bClosing && m_pRoot)
    {
        m_pRender->StartRendering(bool(m_quickBinding));
        if(!m_pThread->isRunning())
        {
            m_pThread->start();
        }
    }
}

/// 初始化场景
bool QtSceneGraph::InitSceneGraph()
{
    /// 创建资源加载器
    m_pResourceLod = new CResourceLod;
    m_pResourceLod->InitPath(GetDataPath());

    /// 创建主视口
    m_pMainWindow = new QtWindow(this,m_pRender,m_pThread,0);
    m_pMainWindow->InitWindow();
    auto pViewPoint = static_cast<QtViewPort*>(m_pMainWindow->GetMainViewPoint());

    /// 加载标绘接口
    LoadPlot();
    if(!m_pPlot)
    {
        return false;
    }
    m_pPlot->RegisterPlotType();

    /// 加载工具接口
    LoadTool();
    if(!m_pTool)
    {
        return false;
    }
    m_pTool->RegisterTool();


    m_pRoot = m_pPlot->CreateSceneGroup(STANDARD_GROUP);
    if(!m_pRoot || !m_pRoot->AsOsgSceneNode() ||
       !m_pRoot->AsOsgSceneNode()->GetRealNode())
    {
        return false;
    }

    /// 如果是Map则加载earth文件
    switch(m_emType)
    {
    case SCENEGRAPH_2D:
    case SCENEGRAPH_3D:
    case SCENEGRAPH_USER_EARTH:
        LoadMap();
        if(!m_pMap || !m_pMap->AsOsgSceneNode())
        {
            return false;
        }
        m_pMap->AsOsgSceneNode()->Init();
        /// 默认地图必须已成功生效；用户地图允许稍后载入。
        if((m_emType == SCENEGRAPH_2D || m_emType == SCENEGRAPH_3D) &&
           !ReadMapState(m_pMap).node.valid())
        {
            return false;
        }
        if(!m_pRoot->AddSceneNode(m_pMap))
        {
            return false;
        }
        break;
    }


    ///将主视图关联到渲染器
    m_pRender->AddView(pViewPoint);

    /// 开始渲染循环
    m_pRender->moveToThread(m_pThread);
    return true;
}

/// 返回主窗口
IWindow *QtSceneGraph::GetMainWindow()
{
    return(m_pMainWindow);
}

/// 加载标绘接口
void QtSceneGraph::LoadPlot()
{
    typedef IPlot* (*CreatePlotFnc)(ISceneGraph*);
    const auto create = ScenePlugins::ResolveMain<CreatePlotFnc>("Plot","CreatePlot");
    if(create != nullptr)
    {
        m_pPlot = create(this);
    }
}

/// 加载工具
void QtSceneGraph::LoadTool()
{
    typedef ITool* (*CreateToolFnc)(ISceneGraph*);
    const auto create = ScenePlugins::ResolveMain<CreateToolFnc>("Tool","CreateToolSelector");
    if(create != nullptr)
    {
        m_pTool = create(this);
    }
}

/// 加载地图
void QtSceneGraph::LoadMap()
{
    const char* type = nullptr;
    switch(m_emType)
    {
    case SCENEGRAPH_2D:
        type = "IMap2D";
        break;
    case SCENEGRAPH_3D:
        type = "IMap3D";
        break;
    case SCENEGRAPH_USER_EARTH:
        type = "IMapUser";
        break;
    default:
        return;
    }
    auto node = m_pPlot->CreateSceneNode(type);
    m_pMap = node ? node->AsIMap() : nullptr;
}

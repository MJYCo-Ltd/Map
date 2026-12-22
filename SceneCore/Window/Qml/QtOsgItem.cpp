#include "../QtFBOWindow.h"
#include "QtOsgRenderer.h"
#include "SceneGraph/QtSceneGraph.h"
#include "SceneGraph/SceneGraphManager.h"
#include "../QtWindow.h"
#include <ISceneCore.h>
#include <QTimer>
#include <QQuickWindow>
#include <QScreen>
#include <QThread>

QtOsgItem::QtOsgItem(QQuickItem *parent):
    QQuickFramebufferObject(parent)
{
    setMirrorVertically(true);
    setAcceptHoverEvents(true);
    setAcceptedMouseButtons(Qt::AllButtons);
    m_pTimer = new QTimer(this);
    connect(m_pTimer,&QTimer::timeout,this,&QtOsgItem::EvnetCall);
}

QtOsgItem::~QtOsgItem()
{
    Q_ASSERT(QThread::currentThread() == thread());
    m_bDestroying = true;
    m_pTimer->stop();
    QtSceneGraph* attached = nullptr;
    if(m_binding)
    {
        std::lock_guard<std::mutex> lock(m_binding->mutex);
        attached = m_binding->scene;
    }
    if(attached)
    {
        attached->SetQuickItem(nullptr);
    }
    m_binding.reset();
    if(m_pSceneGraph)
    {
        auto scene = static_cast<QtSceneGraph*>(m_pSceneGraph);
        /// 保留的场景不能在本条目成员析构后再回调本条目。
        QObject::disconnect(scene,nullptr,this,nullptr);
        m_pSceneGraph = nullptr;
        /// 显式重绑到其他活条目的场景交由管理器继续管理。
        if(m_manager && !scene->IsUnderQML())
        {
            ISceneGraph* target = scene;
            m_manager->DeleteSceneGraph(target);
        }
    }
}

void QtOsgItem::setType(QtOsgItem::ItemType type)
{
    if(m_pSceneGraph)
    {
        return;
    }
    auto core = GetSceneCore();
    if(!core)
    {
        return;
    }
    auto manager = core->GetSceneGraphManager();
    m_manager = static_cast<CSceneGraphManager*>(manager);
    m_emType = type;
    switch (m_emType)
    {
    case Item_2DMAP:
        m_pSceneGraph = manager->CreateSceneGraph(ISceneGraph::SCENEGRAPH_2D);
        break;
    case Item_User:
        m_pSceneGraph = manager->CreateSceneGraph(ISceneGraph::SCENEGRAPH_USER);
        break;
    default:
        m_pSceneGraph = manager->CreateSceneGraph(ISceneGraph::SCENEGRAPH_3D);
        break;
    }
    if(!m_pSceneGraph)
    {
        return;
    }
    m_pSceneGraph->SetQuickItem(this);
    auto scene = static_cast<QtSceneGraph*>(m_pSceneGraph);
    connect(scene,&QObject::destroyed,this,[this, scene]()
    {
        if(m_pSceneGraph == scene)
        {
            m_pSceneGraph = nullptr;
        }
    });
}

QQuickFramebufferObject::Renderer *QtOsgItem::createRenderer() const
{
    return(new QtOsgRenderer(m_binding,++m_rendererSerial));
}

/// 设置帧率
void QtOsgItem::setFrameRate(int nFrameRate)
{
    if(nFrameRate > 0 && nFrameRate != m_nFrameRate)
    {
        m_nFrameRate = nFrameRate;
        if(m_pTimer->isActive())
        {
            m_pTimer->setInterval(qMax(1,1000/m_nFrameRate));
        }
    }
}

void QtOsgItem::SetBinding(const std::shared_ptr<QtQuickBinding>& binding)
{
    m_pTimer->stop();
    m_binding = binding;
    m_retryGeneration = 0;
    m_retryCount = 0;
    if(!m_bDestroying)
    {
        update();
    }
}

/// 只在 GUI 所属线程接收当前绑定、当前渲染器的就绪通知。
void QtOsgItem::Ready(const std::shared_ptr<QtQuickBinding>& binding, quint64 renderer)
{
    if(m_binding != binding || !window())
    {
        return;
    }
    QtSceneGraph* scene = nullptr;
    {
        std::lock_guard<std::mutex> lock(binding->mutex);
        if(!binding->scene || binding->item != this ||
           binding->renderer != renderer || renderer != m_rendererSerial ||
           !binding->ready)
        {
            return;
        }
        scene = binding->scene;
        binding->guiReady = true;
    }
    m_rScal=window()->devicePixelRatio();
    scene->Run();
    m_pTimer->start(qMax(1,1000/m_nFrameRate));
    update();
}

// Only the GUI owns the budget. Tokens invalidate queued work without waiting
// for a render thread which may itself be waiting for OSG.
void QtOsgItem::Retry(const std::shared_ptr<QtQuickBinding>& binding,
                      quint64 renderer, quint64 generation)
{
    if(m_bDestroying || m_binding != binding || m_rendererSerial != renderer ||
       binding->retryGeneration.load() != generation)
    {
        return;
    }
    m_pTimer->stop();
    if(m_retryGeneration != generation)
    {
        m_retryGeneration = generation;
        m_retryCount = 0;
    }
    if(m_retryCount == 6)
    {
        binding->retryPending.store(0);
        return;
    }
    const int delay = 25 << m_retryCount++;
    QTimer::singleShot(delay,this,[this,binding,renderer,generation]()
    {
        if(m_bDestroying || m_binding != binding || m_rendererSerial != renderer ||
           binding->retryGeneration.load() != generation)
        {
            return;
        }
        quint64 pending = generation;
        if(binding->retryPending.compare_exchange_strong(pending,0))
        {
            update();
        }
    });
}

void QtOsgItem::EvnetCall()
{
    if(!EventWindow() || !window())
    {
        m_pTimer->stop();
        return;
    }
    update();
}

QtFBOWindow* QtOsgItem::EventWindow() const
{
    if(!m_binding)
    {
        return nullptr;
    }
    std::lock_guard<std::mutex> lock(m_binding->mutex);
    if(!m_binding->scene || m_binding->item != this ||
       m_binding->renderer != m_rendererSerial ||
       !m_binding->ready || !m_binding->guiReady)
    {
        return nullptr;
    }
    /// 调用方与场景销毁同属 GUI 线程；返回后不持锁转发事件。
    auto mainWindow = static_cast<QtWindow*>(m_binding->scene->GetMainWindow());
    return mainWindow ? mainWindow->GetOsgWindow() : nullptr;
}

/// 按键按下
void QtOsgItem::keyPressEvent(QKeyEvent *event)
{
    if(auto window = EventWindow())
    {
        window->KeyPress(event);
    }
    event->accept();
}

/// 按键弹起
void QtOsgItem::keyReleaseEvent(QKeyEvent *event)
{
    if(auto window = EventWindow())
    {
        window->KeyUp(event);
    }
    event->accept();
}

/// 鼠标按下消息
void QtOsgItem::mousePressEvent(QMouseEvent * event)
{
    if(auto window = EventWindow())
    {
        window->MousePress(event,m_rScal);
    }
    event->accept();
}

/// 鼠标弹起消息
void QtOsgItem::mouseReleaseEvent(QMouseEvent *event)
{
    if(auto window = EventWindow())
    {
        window->MouseUp(event,m_rScal);
    }
    event->accept();
}

void QtOsgItem::mouseMoveEvent(QMouseEvent *event)
{
    if(auto window = EventWindow())
    {
        window->MouseMove(event,m_rScal);
    }
    event->accept();
}

///// 鼠标双击
void QtOsgItem::mouseDoubleClickEvent(QMouseEvent *event)
{
    if(auto window = EventWindow())
    {
        window->MouseDouble(event,m_rScal);
    }
    QQuickFramebufferObject::mouseDoubleClickEvent(event);
}

/// 添加滚轮
void QtOsgItem::wheelEvent(QWheelEvent *event)
{
    if(auto window = EventWindow())
    {
        window->WheelEvent(event);
    }
    QQuickFramebufferObject::wheelEvent(event);
}

/// 触屏消息
void QtOsgItem::touchEvent(QTouchEvent *event)
{
    if(auto window = EventWindow())
    {
        window->TouchEvent(event);
    }

    QQuickFramebufferObject::touchEvent(event);
}

/// 光标移动
void QtOsgItem::hoverMoveEvent(QHoverEvent *event)
{
    if(auto window = EventWindow())
    {
        window->HoverMove(event,m_rScal);
    }
    QQuickFramebufferObject::hoverMoveEvent(event);
}

void QtOsgItem::dropEvent(QDropEvent *event)
{
    if(auto window = EventWindow())
    {
        window->Drop(event,m_rScal);
    }
    QQuickFramebufferObject::dropEvent(event);
}

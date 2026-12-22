#include <osg/OperationThread>
#include <algorithm>
#include <QCoreApplication>
#include <QThread>
#include <QOpenGLContext>
#include <QOffscreenSurface>
#include <QOpenGLFunctions>
#include <QVersionNumber>
#include <QByteArray>
#include <osg/State>
#include <Inner/OsgExtern/OsgExtern.h>
#include <Inner/IOsgSceneNode.h>
#include <Inner/OsgExtern/IOsgMapSceneNode.h>
#include <SceneGraph/ISceneGroup.h>
#include "QtRender.h"
#include "QtViewPort.h"
#include "Window/QtFBOWindow.h"

#ifdef _MSC_VER
#pragma comment(lib,"opengl32.lib")
#endif

/// 渲染
QtRender::QtRender(QObject *parent) :
    QObject(parent),
    m_pOsgViewer(new osgViewer::CompositeViewer)
{
    m_pOsgViewer->addUpdateOperation(new CRenderThreadCall(this));
    m_pOsgViewer->setKeyEventSetsDone(0);
    m_pOsgViewer->setThreadingModel(osgViewer::ViewerBase::CullThreadPerCameraDrawSingle);
}

QtRender::~QtRender()
{
    Release();
}

/// 增加视图
void QtRender::AddView(QtViewPort *pViewPort)
{
    if(!pViewPort || m_bClosing.load())
    {
        return;
    }

    osg::ref_ptr<osgViewer::View> view = pViewPort->GetOsgView();
    Execute([this, pViewPort, view]()
    {
        if(m_bClosing.load() || !m_pOsgViewer ||
           std::find(m_viewPorts.begin(),m_viewPorts.end(),pViewPort) != m_viewPorts.end())
        {
            return;
        }

        const bool reset = m_pOsgViewer->isRealized();
        m_pOsgViewer->stopThreading();
        if(reset)
        {
            m_bResetThread.store(true);
        }
        m_viewPorts.push_back(pViewPort);
        auto scene = pViewPort->m_pSceneGraph;
        auto root = scene->GetRoot();
        auto osgRoot = root ? root->AsOsgSceneNode() : nullptr;
        /// 先安装场景树，再安装地图操作器，避免其地图绑定被场景根覆盖。
        view->setSceneData(osgRoot ? osgRoot->GetRealNode() : nullptr);
        pViewPort->SyncMapView(ReadMapState(scene->GetMap()));

        auto window = dynamic_cast<QtFBOWindow*>(view->getCamera()->getGraphicsContext());
        if(window && !window->IsInit())
        {
            /// 尚未创建 Qt 上下文的视口不能交给 OSG realize。
            if(std::find(m_pendingViews.begin(),m_pendingViews.end(),view) == m_pendingViews.end())
            {
                m_pendingViews.push_back(view);
            }
            return;
        }
        m_pOsgViewer->addView(view.get());
    });
}

/// 移除视图
void QtRender::RemoveView(QtViewPort *pViewPort)
{
    if(!pViewPort)
    {
        return;
    }

    osg::ref_ptr<osgViewer::View> view = pViewPort->GetOsgView();
    Execute([this, pViewPort, view]()
    {
        auto registered = std::find(m_viewPorts.begin(),m_viewPorts.end(),pViewPort);
        if(registered == m_viewPorts.end())
        {
            return;
        }
        /// 必须先撤销业务对象登记，包括 pending 和查看器已释放的路径。
        m_viewPorts.erase(registered);

        auto pending = std::find(m_pendingViews.begin(),m_pendingViews.end(),view);
        if(pending != m_pendingViews.end())
        {
            /// 尚未接入查看器，不访问其上下文或执行 OSG 移除。
            m_pendingViews.erase(pending);
            return;
        }
        if(!m_pOsgViewer)
        {
            return;
        }

        /// 等待绘制线程退出后再解除视口及其图形资源。
        m_pOsgViewer->stopThreading();
        std::vector<osg::ref_ptr<osg::Camera>> cameras;
        cameras.push_back(view->getCamera());
        for(unsigned int i = 0; i < view->getNumSlaves(); ++i)
        {
            cameras.push_back(view->getSlave(i)._camera);
        }
        const bool sharedContext = std::any_of(cameras.begin(),cameras.end(),
            [this](const osg::ref_ptr<osg::Camera>& camera)
            {
                auto context = camera->getGraphicsContext();
                return context && std::any_of(m_viewPorts.begin(),m_viewPorts.end(),
                    [context](QtViewPort* viewport)
                    {
                        auto other = viewport->GetOsgView();
                        if(other->getCamera()->getGraphicsContext() == context)
                        {
                            return true;
                        }
                        for(unsigned int i = 0; i < other->getNumSlaves(); ++i)
                        {
                            if(other->getSlave(i)._camera->getGraphicsContext() == context)
                            {
                                return true;
                            }
                        }
                        return false;
                    });
            });
        if(sharedContext)
        {
            /// 同一上下文仍有消费者，先解除共享场景，再清理本视口相机。
            view->setSceneData(nullptr);
        }
        for(const auto& camera : cameras)
        {
            osg::GraphicsContext* context = camera->getGraphicsContext();
            if(context && context->makeCurrent())
            {
                if(view->getSceneData())
                {
                    view->getSceneData()->releaseGLObjects(context->getState());
                }
                camera->releaseGLObjects(context->getState());
                context->releaseContext();
            }
        }
        m_pOsgViewer->removeView(view.get());
        if(!m_bClosing.load() && m_pOsgViewer->isRealized())
        {
            m_bResetThread.store(true);
        }
    });
}

/// 添加更新操作
void QtRender::AddUpdateOperation(osg::Operation *pUpdate)
{
    osg::ref_ptr<osg::Operation> operation = pUpdate;
    if(!operation)
    {
        return;
    }

    if(!m_bClosing.load())
    {
        m_pOsgViewer->addUpdateOperation(operation.get());
    }
    else if(m_bStopped.load())
    {
        /// 业务析构期间仍允许 OSG 清理操作，且不再等待下一帧。
        Execute([this, operation]()
        {
            if(m_pOsgViewer)
            {
                (*operation)(m_pOsgViewer.get());
            }
        });
    }
}

/// 重新构建线程
void QtRender::ResetupThread()
{
    if(!m_bClosing.load())
    {
        m_bResetThread.store(true);
    }
}

/// 订阅消息
void QtRender::SubMessage(RenderCall *pRenderCall)
{
    if(pRenderCall && !m_bClosing.load())
    {
        m_callbacks.Add(pRenderCall);
    }
}

/// 更新渲染
void QtRender::UpdateRender()
{
    if(m_bClosing.load())
    {
        return;
    }

    /// 当线程需要修改时
    if(m_bResetThread.exchange(false))
    {
        if (m_pOsgViewer->areThreadsRunning())
        {
            m_pOsgViewer->stopThreading();
        }

        if(m_pOsgViewer->isRealized() &&
           osgViewer::ViewerBase::SingleThreaded != m_pOsgViewer->getThreadingModel())
        {
            m_pOsgViewer->setUpThreading();
        }

    }
    for(auto viewport : m_viewPorts)
    {
        viewport->RestoreMapViewPoint();
    }
    m_callbacks.Dispatch();
}

void QtRender::SyncMapViews(const OsgMapState& state)
{
    if(m_bClosing.load())
    {
        return;
    }
    Execute([this, state]()
    {
        if(m_bClosing.load())
        {
            return;
        }
        /// 登记包含尚未接入 CompositeViewer 的等待视口。
        for(auto viewport : m_viewPorts)
        {
            viewport->SyncMapView(state);
        }
    });
}

void QtRender::BeginClose()
{
    m_bClosing.store(true);
    m_callbacks.Close();
}

void QtRender::StartRendering(bool requestFrame)
{
    if(!m_bClosing.load() && (!m_bRunning.exchange(true) || requestFrame))
    {
        QCoreApplication::postEvent(this,new QEvent(static_cast<QEvent::Type>(RENDER_START)));
    }
}

void QtRender::Execute(const std::function<void()>& operation)
{
    if(QThread::currentThread() == thread())
    {
        operation();
        return;
    }

    /// Run 之前也需要一个有效事件循环完成上下文清理。
    if(!thread()->isRunning())
    {
        thread()->start();
    }
    QMetaObject::invokeMethod(this, operation, Qt::BlockingQueuedConnection);
}

void QtRender::ReleaseWindow(QtFBOWindow* pWindow)
{
    Execute([pWindow]()
    {
        pWindow->ReleaseGraphics();
    });
}

bool QtRender::PrepareQuickContext(QtFBOWindow* window,QOpenGLContext* share)
{
    if(!window || !share || m_bClosing.load() || window->IsClosing() ||
       !share->isValid() || share->thread() != QThread::currentThread() ||
       QOpenGLContext::currentContext() == share ||
       window->m_pRenderThread != thread())
    {
        return false;
    }

    osg::ref_ptr<QtFBOWindow> retainedWindow = window;
    if(window->IsInit() && window->m_pOpenglContext &&
       window->m_pOpenglContext->isValid() &&
       QOpenGLContext::areSharing(window->m_pOpenglContext,share))
    {
        return true;
    }
    /// 创建失败不触碰原上下文；此处不需要 OSG 线程反调 QML。
    QOpenGLContext* candidate = window->CreateSharedContext(share);
    if(!candidate)
    {
        return false;
    }

    bool prepared = false;
    Execute([this, retainedWindow, candidate, &prepared]()
    {
        QtFBOWindow* window = retainedWindow.get();
        if(m_bClosing.load() || window->IsClosing() || !m_pOsgViewer)
        {
            delete candidate;
            return;
        }
        /// Execute 位于帧间；停止 OSG 绘制线程后才能接管窗口资源。
        m_pOsgViewer->stopThreading();
        if(m_pOsgViewer->isRealized())
        {
            m_bResetThread.store(true);
        }
        /// 在实际使用线程验证表面兼容性，失败时保留原上下文供重试。
        if(!candidate->makeCurrent(window->m_pOffScreenSurface))
        {
            delete candidate;
            return;
        }
        /// 检查 OSG 实际链接的全局入口，不能仅依赖 Qt 的上下文有效性。
        const QByteArray version(reinterpret_cast<const char*>(::glGetString(GL_VERSION)));
        bool compatible = !candidate->isOpenGLES() &&
                QVersionNumber::fromString(QString::fromLatin1(version)) >= QVersionNumber(3,3);
        const GLenum properties[] = {GL_VERSION,GL_VENDOR,GL_RENDERER};
        for(GLenum property : properties)
        {
            if(!compatible)
            {
                break;
            }
            const QByteArray systemValue(reinterpret_cast<const char*>(::glGetString(property)));
            const QByteArray qtValue(reinterpret_cast<const char*>(
                candidate->functions()->glGetString(property)));
            compatible = !systemValue.isEmpty() && systemValue == qtValue;
        }
        candidate->doneCurrent();
        if(!compatible)
        {
            delete candidate;
            return;
        }

        if(window->m_pOpenglContext)
        {
            osg::State* state = window->getState();
            const unsigned int oldContextID = state->getContextID();
            const osg::GraphicsContext::Cameras cameras = window->getCameras();
            std::vector<osg::ref_ptr<osg::Node>> scenes;
            for(auto camera : cameras)
            {
                auto view = dynamic_cast<osgViewer::View*>(camera->getView());
                osg::ref_ptr<osg::Node> scene = view ? view->getSceneData() : nullptr;
                if(scene.valid() && std::find(scenes.begin(),scenes.end(),scene) == scenes.end())
                {
                    scenes.push_back(scene);
                }
            }
            const bool current = window->m_pOpenglContext->isValid() &&
                    window->m_pOpenglContext->makeCurrent(window->m_pOffScreenSurface);
            if(current)
            {
                for(const auto& scene : scenes)
                {
                    scene->releaseGLObjects(state);
                }
                for(auto camera : cameras)
                {
                    camera->releaseGLObjects(state);
                }
            }
            window->ClearGraphics(true);

            /// 旧 ID 尚占用时分配新 ID，隔离跨共享组的 OSG 缓存。
            const unsigned int newContextID = osg::GraphicsContext::createNewContextID();
            state->setContextID(newContextID);
            osg::GraphicsContext::decrementContextIDUsageCount(oldContextID);
            const unsigned int contextCount = osg::GraphicsContext::getMaxContextID() + 1;
            for(const auto& scene : scenes)
            {
                scene->resizeGLObjectBuffers(contextCount);
            }
            for(auto camera : cameras)
            {
                camera->resizeGLObjectBuffers(contextCount);
            }
        }
        window->m_pOpenglContext = candidate;
        window->m_bInit.store(true,std::memory_order_release);
        prepared = true;
    });
    return prepared;
}

/// 响应发送的消息
bool QtRender::event(QEvent *e)
{
    switch (int(e->type()))
    {
    case RENDER_INIT:
        return true;
    case RENDER_START:
        Render();
        return true;
    case RENDER_RESIZE:
        Resize(static_cast<RenderResize*>(e));
        return true;
    case RENDER_STOP:
        Release();
        return true;
    default:
        return QObject::event(e);
    }
}

/// 重置窗口
void QtRender::Resize(RenderResize* pRenderResize)
{
    osg::ref_ptr<QtFBOWindow> window;
    if(!m_bClosing.load() && pRenderResize->GetSender(window) && !window->IsClosing())
    {
        window->ReSize(pRenderResize->GetSize());
    }
}

/// 渲染引擎
void QtRender::Render()
{
    if(m_bClosing.load() || !m_bRunning.load() || !m_pOsgViewer)
    {
        return;
    }

    bool stopped = false;
    for(auto it = m_pendingViews.begin(); it != m_pendingViews.end(); )
    {
        auto window = dynamic_cast<QtFBOWindow*>((*it)->getCamera()->getGraphicsContext());
        if(window && (!window->IsInit() || window->IsClosing()))
        {
            ++it;
            continue;
        }
        if(!stopped)
        {
            const bool reset = m_pOsgViewer->isRealized();
            m_pOsgViewer->stopThreading();
            if(reset)
            {
                m_bResetThread.store(true);
            }
            stopped = true;
        }
        m_pOsgViewer->addView(it->get());
        it = m_pendingViews.erase(it);
    }
    if(m_pOsgViewer->getNumViews() == 0)
    {
        return;
    }
    m_pOsgViewer->frame();
    if(!m_bClosing.load())
    {
        emit RenderAFrame();
    }
}

/// 释放资源
void QtRender::Release()
{
    BeginClose();
    if(m_pOsgViewer && !m_bStopped.load())
    {
        m_pOsgViewer->setDone(true);
        m_pOsgViewer->stopThreading();
        m_bStopped.store(true);
    }
}

RenderResize::RenderResize(QtFBOWindow *pFBOWindow, const QSize &rSize):
    QEvent(static_cast<Type>(RENDER_RESIZE)),
    m_pFBOWindow(pFBOWindow),
    m_stSize(rSize)
{
}

RenderResize::~RenderResize() = default;

bool RenderResize::GetSender(osg::ref_ptr<QtFBOWindow>& sender)
{
    return m_pFBOWindow.lock(sender);
}

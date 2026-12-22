#include <QOpenGLFramebufferObjectFormat>
#include <QOpenGLFunctions>
#include <QOpenGLContext>
#include <atomic>
#include "QtOsgRenderer.h"
#include "SceneGraph/QtSceneGraph.h"
#include "SceneGraph/QtRender.h"
#include "../QtWindow.h"
#include "../MyShader.h"

struct QtOsgFrame
{
    std::atomic<uint> texture{0};
    std::atomic<bool> available{false};
};

QtOsgRenderer::QtOsgRenderer(const std::shared_ptr<QtQuickBinding>& binding,
                           quint64 renderer):
    m_binding(binding),
    m_renderer(renderer),
    m_frame(std::make_shared<QtOsgFrame>())
{
    if(m_binding)
    {
        std::lock_guard<std::mutex> lock(m_binding->mutex);
        if(m_binding->scene && m_binding->item)
        {
            ResetRetryLocked();
            m_binding->renderer = m_renderer;
            m_binding->ready = false;
            m_binding->guiReady = false;
        }
    }
}

QtOsgRenderer::~QtOsgRenderer()
{
    QObject::disconnect(m_frameConnection);
    if(m_binding)
    {
        std::lock_guard<std::mutex> lock(m_binding->mutex);
        if(m_binding->renderer == m_renderer)
        {
            ResetRetryLocked();
            m_binding->renderer = 0;
            m_binding->ready = false;
            m_binding->guiReady = false;
        }
    }
    delete m_pProgram;
    delete m_pVao;
}

void QtOsgRenderer::ResetRetryLocked()
{
    if(m_binding)
    {
        ++m_binding->retryGeneration;
        m_binding->retryPending.store(0);
    }
}

void QtOsgRenderer::RetryLocked()
{
    const quint64 generation = m_binding->retryGeneration.load();
    quint64 pending = 0;
    if(!m_binding->retryPending.compare_exchange_strong(pending,generation))
    {
        return;
    }
    auto binding = m_binding;
    auto item = binding->item;
    const quint64 renderer = m_renderer;
    QMetaObject::invokeMethod(item,[item,binding,renderer,generation]()
    {
        item->Retry(binding,renderer,generation);
    },Qt::QueuedConnection);
}

bool QtOsgRenderer::PrepareLocked()
{
    if(!m_binding->scene || !m_binding->item ||
       m_binding->renderer != m_renderer)
    {
        return false;
    }
    auto context = QOpenGLContext::currentContext();
    if(!context)
    {
        return false;
    }
    if(!m_bInitOpengl)
    {
        m_pProgram = new QOpenGLShaderProgram;
        m_pVao = new QOpenGLVertexArrayObject;
        if(!m_pVao->create() ||
           !m_pProgram->addCacheableShaderFromSourceCode(QOpenGLShader::Vertex,vertexShaderSource) ||
           !m_pProgram->addCacheableShaderFromSourceCode(QOpenGLShader::Fragment,fragmentShaderSource) ||
           !m_pProgram->link())
        {
            delete m_pProgram;
            m_pProgram = nullptr;
            delete m_pVao;
            m_pVao = nullptr;
            return false;
        }
        m_bInitOpengl = true;
    }
    if(m_bPrepared)
    {
        return m_binding->ready;
    }

    auto mainWindow = static_cast<QtWindow*>(m_binding->scene->GetMainWindow());
    auto window = mainWindow ? mainWindow->GetOsgWindow() : nullptr;
    auto render = static_cast<QtRender*>(m_binding->scene->SceneGraphRender());
    if(!window || !render || m_size.isEmpty())
    {
        return false;
    }
    if(!m_frameConnection)
    {
        auto frame = m_frame;
        /// 此回调只在 OSG 帧完成时发布纹理，不等待绑定锁或 GUI。
        /// 场景先停帧并排空 OSG 操作，再释放窗口和信号发送者。
        m_frameConnection = connect(render,&QtRender::RenderAFrame,this,[frame, window]()
        {
            frame->texture.store(window->GetFBOTextureID(),std::memory_order_relaxed);
            frame->available.store(true,std::memory_order_release);
        },Qt::DirectConnection);
    }

    /// 尺寸事件排在同步准备之前，成功返回后丢弃此前的帧通知。
    QCoreApplication::postEvent(render,new RenderResize(window,m_size));
    auto surface = context->surface();
    context->doneCurrent();
    const bool prepared = render->PrepareQuickContext(window,context);
    const bool restored = context->makeCurrent(surface);
    if(!prepared || !restored)
    {
        return false;
    }
    m_frame->available.store(false,std::memory_order_release);
    m_frame->texture.store(0,std::memory_order_relaxed);
    m_bPrepared = true;
    ResetRetryLocked();
    m_binding->ready = true;
    m_binding->guiReady = false;
    auto binding = m_binding;
    auto item = binding->item;
    const quint64 renderer = m_renderer;
    QMetaObject::invokeMethod(item,[item, binding, renderer]()
    {
        item->Ready(binding,renderer);
    },Qt::QueuedConnection);
    return true;
}

/// 开始渲染
void QtOsgRenderer::render()
{
    auto context = QOpenGLContext::currentContext();
    if(!context)
    {
        return;
    }
    auto f = context->functions();
    if(!m_binding)
    {
        f->glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        return;
    }
    std::lock_guard<std::mutex> lock(m_binding->mutex);
    if(!m_binding->scene || !m_binding->item ||
       m_binding->renderer != m_renderer ||
       !framebufferObject() || !framebufferObject()->isValid())
    {
        f->glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        return;
    }
    if(!m_bPrepared)
    {
        f->glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    }
    if(!PrepareLocked())
    {
        /// 恢复上下文失败时也只排队重试，不再执行 GL。
        RetryLocked();
        return;
    }
    if(!m_frame->available.exchange(false,std::memory_order_acquire))
    {
        return;
    }

    const uint texture = m_frame->texture.load(std::memory_order_relaxed);
    f->glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    if(texture != 0)
    {
        f->glActiveTexture(GL_TEXTURE0);
        f->glBindTexture(GL_TEXTURE_2D,texture);
        if(m_pProgram->bind())
        {
            QOpenGLVertexArrayObject::Binder vaoBinder(m_pVao);
            f->glDrawArrays(GL_TRIANGLE_STRIP,0,4);
            m_pProgram->release();
            /// 采样完成后才允许生产下一帧，避免跨上下文覆写。
            f->glFinish();
        }
    }
    auto render = static_cast<QtRender*>(m_binding->scene->SceneGraphRender());
    QCoreApplication::postEvent(render,new QEvent(static_cast<QEvent::Type>(RENDER_START)));
}

void QtOsgRenderer::synchronize(QQuickFramebufferObject *pQuickFBO)
{
    auto item = qobject_cast<QtOsgItem*>(pQuickFBO);
    if(!item || item->m_rendererSerial != m_renderer)
    {
        return;
    }
    if(m_binding != item->m_binding)
    {
        if(m_binding)
        {
            std::lock_guard<std::mutex> lock(m_binding->mutex);
            if(m_binding->renderer == m_renderer)
            {
                ResetRetryLocked();
                m_binding->renderer = 0;
                m_binding->ready = false;
                m_binding->guiReady = false;
            }
        }
        QObject::disconnect(m_frameConnection);
        m_frameConnection = QMetaObject::Connection();
        m_frame = std::make_shared<QtOsgFrame>();
        m_binding = item->m_binding;
        m_bPrepared = false;
    }
    if(m_binding)
    {
        std::lock_guard<std::mutex> lock(m_binding->mutex);
        if(m_binding->scene && m_binding->item == item &&
           m_binding->renderer != m_renderer)
        {
            ResetRetryLocked();
            m_binding->renderer = m_renderer;
            m_binding->ready = false;
            m_binding->guiReady = false;
            m_bPrepared = false;
        }
    }
}

QOpenGLFramebufferObject *QtOsgRenderer::createFramebufferObject(const QSize &size)
{
    QOpenGLFramebufferObjectFormat format;
    format.setAttachment(QOpenGLFramebufferObject::CombinedDepthStencil);
    format.setSamples(4);
    auto fbo = new QOpenGLFramebufferObject(size,format);
    m_size = size;
    m_bPrepared = false;
    m_frame->available.store(false,std::memory_order_release);
    m_frame->texture.store(0,std::memory_order_relaxed);
    if(m_binding)
    {
        std::lock_guard<std::mutex> lock(m_binding->mutex);
        if(m_binding->scene && m_binding->item &&
           m_binding->renderer == m_renderer)
        {
            m_binding->ready = false;
            m_binding->guiReady = false;
            ResetRetryLocked();
            if(fbo->isValid() && !PrepareLocked())
            {
                RetryLocked();
            }
        }
    }
    return fbo;
}

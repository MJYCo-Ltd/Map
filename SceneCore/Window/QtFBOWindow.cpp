#include <QSize>
#include <QThread>
#include <QMouseEvent>
#include <QKeyEvent>
#include <QWheelEvent>
#include <QHoverEvent>
#include <QDropEvent>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QOpenGLFramebufferObject>
#include <QOpenGLFunctions>
#include <QSurfaceFormat>
#include <osg/State>
#include <osg/GLObjects>

#include <QThread>

#include <SceneGraph/IWindow.h>
#include <SceneGraph/ViewType.h>
#include "QtEventMap.h"
#include "QtFBOWindow.h"
inline MouseButtonMask ChangeMouseType(QMouseEvent* event)
{
    MouseButtonMask button;
    switch (event->button())
    {
    case Qt::LeftButton: button = LEFT_MOUSE_BUTTON; break;
    case Qt::MiddleButton: button = MIDDLE_MOUSE_BUTTON; break;
    case Qt::RightButton: button = RIGHT_MOUSE_BUTTON; break;
    default: button = UNKNOWN_BUTTON; break;
    }

    return(button);
}

QtFBOWindow::QtFBOWindow(std::list<IWindowMessageObserver *> *pAllObserver)
    :osgViewer::GraphicsWindowEmbedded(0,0,C_WINDOW_WIDTH,C_WINDOW_HEIGHT)
    ,m_stWinSize(C_WINDOW_WIDTH,C_WINDOW_HEIGHT)
    ,m_pOffScreenSurface(new QOffscreenSurface)
{
    // 兼容已有构造调用，只复制初始登记，不借用外部容器。
    if(pAllObserver != nullptr)
    {
        for(auto observer : *pAllObserver)
        {
            m_observers.Add(observer);
        }
    }
    getEventQueue()->windowResize(0, 0, m_stWinSize.width() , m_stWinSize.height());
}

QtFBOWindow::~QtFBOWindow()
{
    BeginClose();
    Q_ASSERT(!m_pOpenglContext);
    delete m_pOffScreenSurface;
}

void QtFBOWindow::ReleaseGraphics()
{
    BeginClose();
    ClearGraphics();
}

void QtFBOWindow::ClearGraphics(bool rebuild)
{
    m_bInit.store(false,std::memory_order_release);
    bool current = false;
    if(m_pOpenglContext)
    {
        Q_ASSERT(QThread::currentThread() == m_pOpenglContext->thread());
        current = m_pOpenglContext->isValid() &&
                (QOpenGLContext::currentContext() == m_pOpenglContext ||
                 (!rebuild && m_pOpenglContext->makeCurrent(m_pOffScreenSurface)));
    }
    osg::State* state = rebuild && m_pOpenglContext ? getState() : nullptr;
    if(state && current)
    {
        state->releaseGLObjects();
        state->reset();
        state->dirtyAllModes();
        state->dirtyAllAttributes();
        state->dirtyAllVertexArrays();
    }
    /// Qt 资源守卫负责在上下文失效时回收，失败时不调用 GL 接口。
    delete m_pRenderFbo;
    delete m_pDisplayFbo;
    m_pRenderFbo = nullptr;
    m_pDisplayFbo = nullptr;
    if(state)
    {
        if(current)
        {
            osg::flushAllDeletedGLObjects(state->getContextID());
        }
        else
        {
            osg::discardAllGLObjects(state->getContextID());
        }
    }
    if(m_pOpenglContext)
    {
        if(current)
        {
            m_pOpenglContext->doneCurrent();
        }
        delete m_pOpenglContext;
        m_pOpenglContext = nullptr;
    }
    m_unTextureID.store(0,std::memory_order_release);
    m_bInitFBO = false;
    if(!rebuild)
    {
        m_bRealized = false;
    }
    m_bCanSwap.store(true,std::memory_order_release);
    m_stTextureSize = QSize();
    setDefaultFboId(0);
}

bool QtFBOWindow::isRealizedImplementation() const
{
    return(m_bRealized);
}

/// 重设窗口大小
void QtFBOWindow::ReSize(const QSize &rWinSize)
{
    if(IsClosing() || m_stWinSize == rWinSize)
    {
        return;
    }
    else
    {
        m_stWinSize = rWinSize;

        /// 重置窗口大小
        getEventQueue()->windowResize(0,0,m_stWinSize.width(),m_stWinSize.height());
        resized(0,0,m_stWinSize.width(),m_stWinSize.height());
        m_bInitFBO = false;
    }
}

/// 初始化FBO
bool QtFBOWindow::InitContext(QOpenGLContext *pToShareContext)
{
    if(IsClosing() || !pToShareContext || !pToShareContext->isValid() ||
       !m_pRenderThread)
    {
        return false;
    }
    /// 已初始化只允许复用同一共享组；跨组重建必须经过 QtRender。
    if(IsInit())
    {
        return m_pOpenglContext && m_pOpenglContext->isValid() &&
                QOpenGLContext::areSharing(m_pOpenglContext,pToShareContext);
    }
    if(m_pOpenglContext)
    {
        return false;
    }
    m_pOpenglContext = CreateSharedContext(pToShareContext);
    if(!m_pOpenglContext)
    {
        return false;
    }

    /// 读取方取得就绪信号后，才能访问已完成转交的上下文。
    m_bInit.store(true,std::memory_order_release);
    return true;
}

QOpenGLContext* QtFBOWindow::CreateSharedContext(QOpenGLContext* share)
{
    if(IsClosing() || !share || !share->isValid() || !m_pRenderThread ||
       !m_pOffScreenSurface->isValid())
    {
        return nullptr;
    }
    QOpenGLContext* context = new QOpenGLContext;
    context->setFormat(share->format());
    context->setShareContext(share);
    if(!context->create() || !context->isValid() ||
       !QOpenGLContext::areSharing(context,share))
    {
        delete context;
        return nullptr;
    }
    context->moveToThread(m_pRenderThread);
    if(context->thread() != m_pRenderThread)
    {
        delete context;
        return nullptr;
    }
    return context;
}

void QtFBOWindow::InitSurface(QThread *pThread)
{
    /// 离屏表面始终在窗口所有者线程创建和销毁。
    m_pRenderThread = pThread;
    if(!m_pOffScreenSurface->isValid() && !IsClosing())
    {
        m_pOffScreenSurface->setFormat(QSurfaceFormat::defaultFormat());
        m_pOffScreenSurface->create();
    }
}

///
uint QtFBOWindow::GetFBOTextureID()
{
    const uint texture = m_unTextureID.load(std::memory_order_acquire);
    m_bCanSwap.store(true,std::memory_order_release);
    return texture;
}

bool QtFBOWindow::realizeImplementation()
{
    // force NVIDIA-style vertex attribute aliasing, since osgEarth
    // makes use of some specific attribute registers. Later we can
    // perhaps create a reservation system for this.
    _state->resetVertexAttributeAlias(false);

    _state->setModeValidity(GL_LIGHTING, false);
    _state->setModeValidity(GL_NORMALIZE, false);
    _state->setModeValidity(GL_RESCALE_NORMAL, false);
    _state->setModeValidity(GL_LINE_STIPPLE, false);
    _state->setModeValidity(GL_LINE_SMOOTH, false);

    m_bRealized = true;
    return(m_bRealized);
}
/// 关联设备上下文
bool QtFBOWindow::makeCurrentImplementation()
{
    if(!IsInit() || !m_pOpenglContext ||
       !m_pOpenglContext->makeCurrent(m_pOffScreenSurface))
    {
        return false;
    }
    if(!m_bInitFBO)
    {
        const auto context = QOpenGLContext::currentContext();
        ConfigurePointSpriteState(_state,context);
        InitFBO();
    }

    /// 设置默认的FBO
    setDefaultFboId(m_pRenderFbo->handle());
    m_pRenderFbo->bind();

    return(true);
}

void QtFBOWindow::ConfigurePointSpriteState(osg::State* state,QOpenGLContext* context)
{
    if(!state || !context) return;
    const auto profile = context->format().profile();
    const bool pointSpriteSupported = !context->isOpenGLES() &&
        profile != QSurfaceFormat::CoreProfile;
    state->setModeValidity(GL_POINT_SPRITE,pointSpriteSupported);
    state->dirtyAllModes();
    if(pointSpriteSupported && QOpenGLContext::currentContext() == context)
        context->functions()->glEnable(GL_POINT_SPRITE);
}

/// 释放设备上下文
bool QtFBOWindow::releaseContextImplementation()
{
    if(!IsInit() || !m_pOpenglContext ||
       QOpenGLContext::currentContext() != m_pOpenglContext)
    {
        return false;
    }
    /// 调用默认的设备
    QOpenGLFramebufferObject::bindDefault();
    m_pOpenglContext->doneCurrent();
    return(true);
}


/// 交换帧缓存区
void QtFBOWindow::swapBuffersImplementation()
{
    if(!IsInit() || !m_pOpenglContext || !m_pRenderFbo ||
       QOpenGLContext::currentContext() != m_pOpenglContext)
    {
        return;
    }
    m_pOpenglContext->functions()->glFinish();

    m_unTextureID.store(m_pRenderFbo->texture(),std::memory_order_release);

    /// 原子领取交换请求，领取之后到达的新请求留给下一帧。
    if(m_bCanSwap.exchange(false,std::memory_order_acq_rel))
    {
        qSwap(m_pRenderFbo, m_pDisplayFbo);
    }
}


/// 初始化 帧缓存对象
void QtFBOWindow::InitFBO()
{
    if(m_bInitFBO)
    {
        return;
    }

    if(nullptr != m_pRenderFbo)
    {
        delete m_pRenderFbo;
        m_pRenderFbo = nullptr;
    }
    if(nullptr != m_pDisplayFbo)
    {
        delete m_pDisplayFbo;
        m_pDisplayFbo=nullptr;
    }

    /// 设置FBO的格式
    QOpenGLFramebufferObjectFormat format;
    format.setAttachment(QOpenGLFramebufferObject::CombinedDepthStencil);
    m_pRenderFbo = new QOpenGLFramebufferObject(m_stWinSize, format);
    m_pDisplayFbo = new QOpenGLFramebufferObject(m_stWinSize,format);
    m_stTextureSize=m_stWinSize;

    m_bInitFBO=true;
}

/// 键盘消息
void QtFBOWindow::keyboardModifiers(QInputEvent *event)
{
    int modkey = event->modifiers() & (Qt::ShiftModifier | Qt::ControlModifier | Qt::AltModifier);
    int mask = 0;
    if (modkey & Qt::ShiftModifier) mask |= osgGA::GUIEventAdapter::MODKEY_SHIFT;
    if (modkey & Qt::ControlModifier) mask |= osgGA::GUIEventAdapter::MODKEY_CTRL;
    if (modkey & Qt::AltModifier) mask |= osgGA::GUIEventAdapter::MODKEY_ALT;

    getEventQueue()->getCurrentEventState()->setModKeyMask(mask);
}

void QtFBOWindow::KeyPress(QKeyEvent *event)
{
    int nKey = QtEventdMap::GetInstance()->ChangeKeyEvent(event);

    int nQtKey = nKey;
    if(event->text().isEmpty())
    {
        nQtKey = event->key();
    }
    int modkey = event->modifiers() & (Qt::ShiftModifier | Qt::ControlModifier | Qt::AltModifier);
    m_observers.Notify([nQtKey,modkey](IWindowMessageObserver* observer)
    {
        observer->KeyDown(nQtKey,modkey);
    });

    keyboardModifiers(event);
    getEventQueue()->keyPress(nKey);
}

void QtFBOWindow::KeyUp(QKeyEvent *event)
{
    int nKey = QtEventdMap::GetInstance()->ChangeKeyEvent(event);

    if(event->text().isEmpty())
    {
        nKey = event->key();
    }
    int modkey = event->modifiers() & (Qt::ShiftModifier | Qt::ControlModifier | Qt::AltModifier);
    m_observers.Notify([nKey,modkey](IWindowMessageObserver* observer)
    {
        observer->KeyUp(nKey,modkey);
    });

    keyboardModifiers(event);
    getEventQueue()->keyRelease(nKey);
}

void QtFBOWindow::MouseDouble(QMouseEvent *event, qreal rScal)
{
    if(!FilterTouchMouse(event)) return;

    m_rMouseX = event->x()*rScal;
    m_rMouseY = event->y()*rScal;

    MouseButtonMask mask = ChangeMouseType(event);
    m_observers.Notify([this,mask](IWindowMessageObserver* observer)
    {
        observer->MouseDblClick(mask,m_rMouseX,m_rMouseY);
    });

    keyboardModifiers(event);
    getEventQueue()->mouseDoubleButtonPress(m_rMouseX,m_rMouseY,QtEventdMap::GetInstance()->ChangeMouseEvent(event));
}

/// 鼠标按下
void QtFBOWindow::MousePress(QMouseEvent *event,qreal rScal)
{
    if(!FilterTouchMouse(event)) return;

    m_rMouseX = event->x()*rScal;
    m_rMouseY = event->y()*rScal;

    MouseButtonMask mask = ChangeMouseType(event);
    m_observers.Notify([this,mask](IWindowMessageObserver* observer)
    {
        observer->MouseDown(mask,m_rMouseX,m_rMouseY);
    });

    keyboardModifiers(event);
    getEventQueue()->mouseButtonPress(m_rMouseX, m_rMouseY, QtEventdMap::GetInstance()->ChangeMouseEvent(event));
}

/// 鼠标弹起
void QtFBOWindow::MouseUp(QMouseEvent *event,qreal rScal)
{
    if(!FilterTouchMouse(event)) return;

    m_rMouseX = event->x()*rScal;
    m_rMouseY = event->y()*rScal;

    MouseButtonMask mask = ChangeMouseType(event);
    m_observers.Notify([this,mask](IWindowMessageObserver* observer)
    {
        observer->MouseUp(mask,m_rMouseX,m_rMouseY);
    });

    keyboardModifiers(event);
    getEventQueue()->mouseButtonRelease(m_rMouseX, m_rMouseY, QtEventdMap::GetInstance()->ChangeMouseEvent(event));
}

/// 鼠标移动
void QtFBOWindow::MouseMove(QMouseEvent *event,qreal rScal)
{
    if(!FilterTouchMouse(event)) return;

    m_rMouseX = event->x()*rScal;
    m_rMouseY = event->y()*rScal;

    MouseButtonMask mask = ChangeMouseType(event);
    m_observers.Notify([this,mask](IWindowMessageObserver* observer)
    {
        observer->MouseMove(mask,m_rMouseX,m_rMouseY);
    });

    keyboardModifiers(event);
    getEventQueue()->mouseMotion(m_rMouseX, m_rMouseY);
}

/// qml的鼠标移动
void QtFBOWindow::HoverMove(QHoverEvent *event, qreal rScal)
{
    m_rMouseX = event->pos().x()*rScal;
    m_rMouseY = event->pos().y()*rScal;

    m_observers.Notify([this](IWindowMessageObserver* observer)
    {
        observer->MouseMove(UNKNOWN_BUTTON,m_rMouseX,m_rMouseY);
    });

    keyboardModifiers(event);
    getEventQueue()->mouseMotion(m_rMouseX, m_rMouseY);
}

/// 拖拽消息
void QtFBOWindow::Drop(QDropEvent *event, qreal rScal)
{
    m_rMouseX = event->pos().x()*rScal;
    m_rMouseY = event->pos().y()*rScal;

    m_observers.Notify([this](IWindowMessageObserver* observer)
    {
        observer->MouseMove(UNKNOWN_BUTTON,m_rMouseX,m_rMouseY);
    });

    getEventQueue()->mouseMotion(m_rMouseX, m_rMouseY);
}

void QtFBOWindow::WheelEvent(QWheelEvent *event)
{
    m_observers.Notify([event](IWindowMessageObserver* observer)
    {
        observer->WheelMove(event->pixelDelta().y());
    });

    keyboardModifiers(event);
    getEventQueue()->mouseScroll(QtEventdMap::GetInstance()->ChangeWheelEvent(event));
}

/// 触屏消息
void QtFBOWindow::TouchEvent(QTouchEvent *event)
{
    int snID = 0;
    QList<QTouchEvent::TouchPoint> touchPoints = event->touchPoints();
    m_vTouchInfo.resize(touchPoints.size());
    osg::ref_ptr<osgGA::GUIEventAdapter> osgEvent(nullptr);

    switch (event->touchPointStates())
    {
    case Qt::TouchPointPressed:
    {
        foreach(const QTouchEvent::TouchPoint& touchPoint, touchPoints)
        {
            if (!osgEvent.valid())
            {
                keyboardModifiers(event);
                osgEvent = getEventQueue()->touchBegan(touchPoint.id(), osgGA::GUIEventAdapter::TOUCH_BEGAN,
                                                       static_cast<float>(touchPoint.pos().x()),
                                                       static_cast<float>(touchPoint.pos().y()));
            }
            else
            {
                osgEvent->addTouchPoint(touchPoint.id(), osgGA::GUIEventAdapter::TOUCH_BEGAN,
                                        static_cast<float>(touchPoint.pos().x()),
                                        static_cast<float>(touchPoint.pos().y()));
            }
            m_vTouchInfo[snID].nId = touchPoint.id();
            m_vTouchInfo[snID].nX = touchPoint.pos().x();
            m_vTouchInfo[snID].nY = touchPoint.pos().y();
            ++snID;
        }

        m_observers.Notify([this,snID](IWindowMessageObserver* observer)
        {
            observer->TouchPointPress(snID,m_vTouchInfo);
        });
    }
        break;
    case Qt::TouchPointReleased:
    {
        foreach(const QTouchEvent::TouchPoint& touchPoint, touchPoints)
        {
            unsigned int tap_count = static_cast<unsigned int>(touchPoints.size());
            if (!osgEvent.valid())
            {
                keyboardModifiers(event);
                osgEvent = getEventQueue()->touchEnded(touchPoint.id(), osgGA::GUIEventAdapter::TOUCH_ENDED,
                                                       static_cast<float>(touchPoint.pos().x()),
                                                       static_cast<float>(touchPoint.pos().y()), tap_count);
            }
            else
            {
                osgEvent->addTouchPoint(touchPoint.id(), osgGA::GUIEventAdapter::TOUCH_ENDED,
                                        static_cast<float>(touchPoint.pos().x()),
                                        static_cast<float>(touchPoint.pos().y()));
            }
            m_vTouchInfo[snID].nId = touchPoint.id();
            m_vTouchInfo[snID].nX = touchPoint.pos().x();
            m_vTouchInfo[snID].nY = touchPoint.pos().y();
            ++snID;
        }

        m_observers.Notify([this,snID](IWindowMessageObserver* observer)
        {
            observer->TouchPointReleased(snID,m_vTouchInfo);
        });
    }
        break;
    default:
    {
        foreach(const QTouchEvent::TouchPoint& touchPoint, touchPoints)
        {

            if (!osgEvent.valid())
            {
                keyboardModifiers(event);
                osgEvent = getEventQueue()->touchMoved(touchPoint.id(), osgGA::GUIEventAdapter::TOUCH_MOVED,
                                                       static_cast<float>(touchPoint.pos().x()),
                                                       static_cast<float>(touchPoint.pos().y()));
            }
            else
            {
                osgEvent->addTouchPoint(touchPoint.id(), osgGA::GUIEventAdapter::TOUCH_MOVED,
                                        static_cast<float>(touchPoint.pos().x()),
                                        static_cast<float>(touchPoint.pos().y()));
            }

            m_vTouchInfo[snID].nId = touchPoint.id();
            m_vTouchInfo[snID].nX = touchPoint.pos().x();
            m_vTouchInfo[snID].nY = touchPoint.pos().y();
            ++snID;
        }

        m_observers.Notify([this,snID](IWindowMessageObserver* observer)
        {
            observer->TouchPointMove(snID,m_vTouchInfo);
        });
    }
        break;
    }
}

bool QtFBOWindow::FilterTouchMouse(QMouseEvent *event)
{
    return(event->source() == Qt::MouseEventNotSynthesized);
}

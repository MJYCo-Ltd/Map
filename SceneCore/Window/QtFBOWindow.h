#ifndef QT_FBOWINDOW_H
#define QT_FBOWINDOW_H

/**
  *  每一个FBOWindow 与一个窗口对应
 **/
#include <list>
#include <atomic>
#include <QSize>
#include <QImage>
#include <osgViewer/GraphicsWindow>
#include <SceneGraph/IWindow.h>
#include <Inner/ThreadSafety/ObserverList.h>


class QOpenGLFramebufferObject;
class QOffscreenSurface;
class QOpenGLContext;
class QThread;

class QMouseEvent;
class QKeyEvent;
class QWheelEvent;
class QTouchEvent;
class QInputEvent;
class QHoverEvent;
class QDropEvent;
class IWindowMessageObserver;
namespace osg { class State; }

class QtFBOWindow:public osgViewer::GraphicsWindowEmbedded
{
    friend class QtRender;
public:
    QtFBOWindow(std::list<IWindowMessageObserver*>* pAllObserver = nullptr);

    ~QtFBOWindow();

    ////////////////////////////// 实现 osgViewer::GraphicsWindowEmbedded 方法////////////////////////////
    bool isRealizedImplementation()const;
    bool realizeImplementation();
    bool makeCurrentImplementation();
    bool releaseContextImplementation();
    void swapBuffersImplementation();
    ////////////////////////////// 实现 osgViewer::GraphicsWindowEmbedded 方法////////////////////////////

    const QSize& GetWinSize(){return(m_stWinSize);}

    /**
     * @brief 初始化设备上下文
     * @param pToShareContext  窗口的设备上下文
     * @attention 是将本窗口的设备上下文
     *                    中的纹理、着色器等 共享
     *                    给 pToShareContext
     */
    bool InitContext(QOpenGLContext *pToShareContext);

    /// OSG treats GL_POINT_SPRITE as invalid in core profiles; initialize it
    /// from the active Qt context before scene state application.
    static void ConfigurePointSpriteState(osg::State* state,QOpenGLContext* context);

    /**
     * @brief 初始化界面
     */
    void InitSurface(QThread *pThread);

    /**
     * @brief 是否初始化
     * @return
     */
    bool IsInit(){return m_bInit.load(std::memory_order_acquire);}

    void BeginClose()
    {
        m_bClosing.store(true);
        m_observers.Close();
    }
    bool IsClosing() const{return m_bClosing.load();}

    bool SubMessage(IWindowMessageObserver* observer){return m_observers.Add(observer);}
    bool UnSubMessage(IWindowMessageObserver* observer){return m_observers.Remove(observer);}

    /**
     * @brief 获取FBO Texture ID
     * @return
     */
    uint GetFBOTextureID();
    const QSize& GetFBOSize(){return(m_stTextureSize);}

    ////////////// 鼠标/键盘/触摸屏 消息处理 ////////////////////////////////////////////
    void keyboardModifiers(QInputEvent* event);
    void KeyPress(QKeyEvent* event);
    void KeyUp(QKeyEvent* event);
    void MouseDouble(QMouseEvent* event,qreal rScal);
    void MousePress(QMouseEvent *event, qreal rScal);
    void MouseUp(QMouseEvent* event, qreal rScal);
    void MouseMove(QMouseEvent* event, qreal rScal);
    void HoverMove(QHoverEvent* event, qreal rScal);
    void Drop(QDropEvent *event,qreal rScal);
    void WheelEvent(QWheelEvent* event);
    void TouchEvent(QTouchEvent* event);
    bool FilterTouchMouse(QMouseEvent *event);
    ////////////// 鼠标/键盘/触摸屏 消息处理 ////////////////////////////////////////////

protected:

    /**
     * @brief 重置窗口大小
     * @param rWinSize
     */
    void ReSize(const QSize& rWinSize);

    /**
     * @brief 初始化帧缓存对象
     */
    void InitFBO();

private:
    /// 仅由渲染线程在视口及 OSG 绘制线程退出后调用。
    void ReleaseGraphics();
    /// 临时重建和永久关闭共用；不关闭观察者或销毁离屏表面。
    void ClearGraphics(bool rebuild = false);
    /// 调用线程创建并验证共享关系，再转交给原渲染线程。
    QOpenGLContext* CreateSharedContext(QOpenGLContext* share);
    std::atomic<bool> m_bClosing{false};
    QThread* m_pRenderThread{};
    std::atomic<bool>                              m_bInit{false};          /// 上下文转交完成后发布就绪
    bool                                           m_bInitFBO{false};       /// 是否初始化 FBO
    std::atomic<bool>                              m_bCanSwap{true};    ///是否可以交换
    bool                                           m_bRealized{false};
    std::atomic<uint>                              m_unTextureID{0};    /// 纹理ID
    QSize                                          m_stWinSize;      /// 窗口大小
    QSize                                          m_stTextureSize;  /// 纹理大小
    qreal                                          m_rMouseX{};
    qreal                                          m_rMouseY{};
    std::vector<TouchInfo>                         m_vTouchInfo;

    QOffscreenSurface    *m_pOffScreenSurface{}; /// 离屏渲染表面
    QOpenGLContext       *m_pOpenglContext{};    /// opengl设备上下文
    QOpenGLFramebufferObject *m_pRenderFbo{};            /// 渲染帧缓存对象
    QOpenGLFramebufferObject *m_pDisplayFbo{};           /// 显示帧缓存对象
    ObserverList<IWindowMessageObserver> m_observers;
};

#endif // FBOWINDOW_H

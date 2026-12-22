#ifndef QTRENDER_H
#define QTRENDER_H

#include <QObject>
#include <QEvent>
#include <QSize>
#include <atomic>
#include <functional>
#include <osg/observer_ptr>
#include <osgViewer/CompositeViewer>
#include <Inner/IRender.h>

class QtFBOWindow;
class QtViewPort;
class QOpenGLContext;
enum RenderEvent
{
    RENDER_INIT = QEvent::Type(QEvent::User + 1),
    RENDER_START,
    RENDER_RESIZE,
    RENDER_STOP
};

/**
 * @brief 窗口大小改变的消息
 */
class RenderResize:public QEvent
{
public:
    RenderResize(QtFBOWindow *pFBOWindow, const QSize& rSize);
    ~RenderResize();

    bool GetSender(osg::ref_ptr<QtFBOWindow>& sender);
    const QSize& GetSize(){return(m_stSize);}
protected:
    osg::observer_ptr<QtFBOWindow> m_pFBOWindow;
    QSize    m_stSize;
};

class QtRender : public QObject,public IRender
{
    friend class QtSceneGraph;
    friend class QtViewPort;
    Q_OBJECT
public:
    explicit QtRender(QObject *parent = nullptr);
    ~QtRender();

    /**
     * @brief 添加视图
     * @param pView 需要添加的视图
     */
    void AddView(QtViewPort* pViewPort);

    /**
     * @brief 移除视图
     * @param pView 需要移除的视图
     */
    void RemoveView(QtViewPort* pViewPort);

    /**
     * @brief 添加更新操作
     * @param pUpdate
     */
    void AddUpdateOperation(osg::Operation* pUpdate);

    /**
     * @brief 重建线程
     */
    void ResetupThread();

    /**
     * @brief 订阅消息
     */
    void SubMessage(RenderCall*pRenderCall);

    /**
     * @brief 更新渲染
     */
    void UpdateRender();

    void SyncMapViews(const OsgMapState& state) override;

    /// 关闭普通回调；当前帧由渲染线程完成。
    void BeginClose();

    /// Run 之前可执行资源操作，但不执行普通帧。
    /// 首次启动或 Quick 就绪请求时投递一帧。
    void StartRendering(bool requestFrame = false);

    /// 在移除窗口的全部视口后释放其渲染资源。
    void ReleaseWindow(QtFBOWindow* pWindow);

    /// QML 渲染线程同步调用；share 已 doneCurrent()。
    /// 调用期间由调用方保持场景存活，并禁止并行 QML 重设。
    bool PrepareQuickContext(QtFBOWindow* window,QOpenGLContext* share);

signals:
    void RenderAFrame();

private:
    bool event(QEvent *e);

    /**
     * @brief 重置窗口
     * @param event
     */
    void Resize(RenderResize *pRenderResize);
    void Render();
    void Release();
    void Execute(const std::function<void()>& operation);
private:
    std::atomic<bool>                        m_bResetThread{false}; /// 重新构建线程
    std::atomic<bool>                        m_bClosing{false};
    std::atomic<bool>                        m_bStopped{false};
    std::atomic<bool>                        m_bRunning{false};
    osg::ref_ptr<osgViewer::CompositeViewer> m_pOsgViewer;    /// 多视口查看器
    std::vector<osg::ref_ptr<osgViewer::View>> m_pendingViews;
    std::vector<QtViewPort*>                  m_viewPorts;    /// 仅由渲染线程登记和消费
    RenderQueue                             m_callbacks;    /// 普通帧回调的唯一入口

};

#endif // QTRENDER_H

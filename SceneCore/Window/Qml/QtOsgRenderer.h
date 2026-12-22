#ifndef QTOSGRENDERER_H
#define QTOSGRENDERER_H

#include <QQuickFramebufferObject>
#include <QOpenGLShaderProgram>
#include <QOpenGLVertexArrayObject>
#include <memory>
#include <Qml/QtOsgItem.h>
#include "../QtFBOWindow.h"

struct QtOsgFrame;

class QtOsgRenderer : public QObject,public QQuickFramebufferObject::Renderer
{
    Q_OBJECT
public:
    QtOsgRenderer(const std::shared_ptr<QtQuickBinding>& binding, quint64 renderer);
    ~QtOsgRenderer();

    /**
     * @brief 渲染函数
     */
    void render();

    /**
     * @brief 同步信息
     * @param pQuickFBO
     */
    void synchronize(QQuickFramebufferObject *pQuickFBO);

    QOpenGLFramebufferObject *createFramebufferObject(const QSize &size);
private:
    friend struct QtQuickRetryTestAccess;
    void RetryLocked();
    void ResetRetryLocked();
    /// 调用方持有绑定锁；这里只同步等待 OSG 线程，不调用 GUI。
    bool PrepareLocked();
    std::shared_ptr<QtQuickBinding> m_binding;
    const quint64 m_renderer;
    std::shared_ptr<QtOsgFrame> m_frame;
    QMetaObject::Connection m_frameConnection;
    QSize m_size;
    QOpenGLShaderProgram* m_pProgram{};
    QOpenGLVertexArrayObject *m_pVao{};
    bool                 m_bInitOpengl{false};
    bool                 m_bPrepared{false};
};

#endif // QTOSGRENDERER_H

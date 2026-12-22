#ifndef QT_OSG_ITEM_H
#define QT_OSG_ITEM_H

/**
 * @brief Qt Quick 的场景节点
 */

#include <QQuickFramebufferObject>
#include <QPointer>
#include <memory>
#include <SceneCore_Global.h>
#include <SceneGraph/ISceneGraph.h>

class QtOsgRenderer;
class QtSceneGraph;
class QtFBOWindow;
class CSceneGraphManager;
class QTimer;
struct QtQuickBinding;

class SCENECORESHARED_EXPORT QtOsgItem:public QQuickFramebufferObject
{
    friend QtOsgRenderer;
    friend QtSceneGraph;
    friend struct QtQuickRetryTestAccess;
    Q_OBJECT
    Q_PROPERTY(ItemType type MEMBER m_emType WRITE setType)
    Q_PROPERTY(int frameRate MEMBER m_nFrameRate WRITE setFrameRate)

public:
    enum ItemType
    {
        Item_2DMAP,
        Item_3DMAP,
        Item_User
    };
    Q_ENUM(ItemType)

    QtOsgItem(QQuickItem *parent = nullptr);
    ~QtOsgItem();

    /**
     * @brief 设置qml显示的类型
     * @param type
     */
    void setType(ItemType type);

    /**
     * @brief 重写父类窗口
     * @return
     */
    Renderer *createRenderer() const;

    /**
     * @brief 设置帧率
     */
    void setFrameRate(int nFrameRate);

protected slots:
    void EvnetCall();

protected:
    void keyPressEvent(QKeyEvent* event);
    void keyReleaseEvent(QKeyEvent* event);
    void mousePressEvent(QMouseEvent *event);
    void mouseReleaseEvent(QMouseEvent* event);
    void mouseMoveEvent(QMouseEvent* event);
    void mouseDoubleClickEvent(QMouseEvent *event);
    void wheelEvent(QWheelEvent *event);
    void touchEvent(QTouchEvent* event);
    void hoverMoveEvent(QHoverEvent* event);
    void dropEvent(QDropEvent *event);

private:
    void SetBinding(const std::shared_ptr<QtQuickBinding>& binding);
    void Ready(const std::shared_ptr<QtQuickBinding>& binding, quint64 renderer);
    void Retry(const std::shared_ptr<QtQuickBinding>& binding, quint64 renderer, quint64 generation);
    QtFBOWindow* EventWindow() const;

    ItemType       m_emType{Item_3DMAP};  /// 创建类型
    int            m_nFrameRate{60};      /// 帧率
    qreal          m_rScal{1.};           /// 缩放系数
    ISceneGraph*   m_pSceneGraph{};/// 场景图
    QPointer<CSceneGraphManager> m_manager;
    std::shared_ptr<QtQuickBinding> m_binding;
    mutable quint64 m_rendererSerial{0};
    QTimer* m_pTimer{};
    quint64 m_retryGeneration{0};
    unsigned m_retryCount{0};
    bool m_bDestroying{false};
};

#endif // OSGITEM_H

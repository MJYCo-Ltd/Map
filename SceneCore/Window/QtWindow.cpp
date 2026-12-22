#include <QWidget>
#include "QtWindow.h"
#include "QtFBOWindow.h"
#include "Widget/QtOsgWindow.h"
#include "SceneGraph/QtViewPort.h"
#include "SceneGraph/QtRender.h"

QtWindow::QtWindow(ISceneGraph *pSceneGraph, QtRender *pRender, QThread* pThread, int nType):
    m_pSceneGraph(pSceneGraph),
    m_pThread(pThread),
    m_pRender(pRender),
    m_pFBOWindow(new QtFBOWindow),
    m_pMainViewPoint(new QtViewPort(pRender,pSceneGraph)),
    m_nType(nType)
{
}

QtWindow::~QtWindow()
{
    m_pFBOWindow->BeginClose();
    if(m_pWindow)
    {
        m_pWindow->SetFBOWindow(nullptr);
        m_pWindow->ConnectRender(nullptr);
    }
    if(m_pWidget)
    {
        delete m_pWidget.data();
    }
    else if(m_pWindow)
    {
        delete m_pWindow.data();
    }

    ReleaseViewPoints();
    m_pRender->ReleaseWindow(m_pFBOWindow.get());
    m_pFBOWindow = nullptr;
}

void QtWindow::ReleaseViewPoints()
{
    for(auto one : m_vOtherViewPoint)
    {
        m_pRender->RemoveView(one);
        delete one;
    }
    m_vOtherViewPoint.clear();
    if(m_pMainViewPoint)
    {
        m_pRender->RemoveView(m_pMainViewPoint);
        delete m_pMainViewPoint;
        m_pMainViewPoint = nullptr;
    }
}

/// 设置帧率
void QtWindow::SetFrameRate(int nRate)
{
    if(nRate >0 && m_nFrameRate != nRate)
    {
        m_nFrameRate = nRate;
        if(nullptr != m_pWindow)
        {
            m_pWindow->ChangeTimer(1000/m_nFrameRate);
        }
    }
}

IViewPort *QtWindow::GetMainViewPoint()
{
    return(m_pMainViewPoint);
}



/// 创建一个新的节点
IViewPort *QtWindow::CreateViewPoint()
{
    auto newOne = new QtViewPort(m_pRender,m_pSceneGraph);

    /// 创建新的视图
    auto pView = newOne->GetOsgView();
    pView->getCamera()->setGraphicsContext(m_pFBOWindow.get());
    /// 普通 Qt 视口绑定非零 FBO，读写其颜色附件。
    pView->getCamera()->setDrawBuffer(GL_COLOR_ATTACHMENT0);
    pView->getCamera()->setReadBuffer(GL_COLOR_ATTACHMENT0);

    m_pRender->AddView(newOne);

    m_vOtherViewPoint.push_back(newOne);

    return(newOne);
}

/// 删除视点节点
bool QtWindow::DeleteViewPoint(IViewPort *& rViewPoint)
{
    auto findResult = find(m_vOtherViewPoint.begin(),m_vOtherViewPoint.end(),rViewPoint);
    if(findResult != m_vOtherViewPoint.end())
    {
        auto qtViewPoint = static_cast<QtViewPort*>(rViewPoint);
        m_pRender->RemoveView(qtViewPoint);
        delete qtViewPoint;
        rViewPoint = nullptr;
        m_vOtherViewPoint.erase(findResult);
        return(true);
    }

    return(false);
}


/// 转换成QWidget
QWidget *QtWindow::ToWidget()
{
    if(m_bCanChange)
    {
        m_pWindow = new QtOsgWindow(m_pThread,m_nType);
        m_pWindow->ChangeTimer(1000/m_nFrameRate);

        m_pWindow->ConnectRender(m_pRender);
        m_pWindow->SetFBOWindow(m_pFBOWindow.get());
        m_pWidget = QWidget::createWindowContainer(m_pWindow.data());
        m_bCanChange = false;
    }

    return(m_pWidget.data());
}

/// 转成QWindow
QWindow *QtWindow::ToWindow()
{
    if(m_bCanChange)
    {
        m_pWindow = new QtOsgWindow(m_pThread,m_nType);
        m_pWindow->ChangeTimer(1000/m_nFrameRate);

        m_pWindow->ConnectRender(m_pRender);
        m_pWindow->SetFBOWindow(m_pFBOWindow.get());
        m_bCanChange = false;
    }

    return(m_pWindow.data());
}

bool QtWindow::SubMessage(IWindowMessageObserver *pObserver)
{
    return m_pFBOWindow->SubMessage(pObserver);
}

bool QtWindow::UnSubMessage(IWindowMessageObserver *pObserver)
{
    return m_pFBOWindow->UnSubMessage(pObserver);
}

/// 初始化窗口
void QtWindow::InitWindow()
{
    if(!m_bInit)
    {
        m_pFBOWindow->InitSurface(m_pThread);
        m_pMainViewPoint->GetOsgView()->getCamera()->setGraphicsContext(m_pFBOWindow.get());
        /// 主视口同样使用 Qt FBO 的颜色附件。
        m_pMainViewPoint->GetOsgView()->getCamera()->setDrawBuffer(GL_COLOR_ATTACHMENT0);
        m_pMainViewPoint->GetOsgView()->getCamera()->setReadBuffer(GL_COLOR_ATTACHMENT0);
        m_pMainViewPoint->GetOsgView()->getCamera()->setNearFarRatio(0.0001);
        m_bInit=true;
    }
}

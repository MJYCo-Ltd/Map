#include <Inner/ILoadResource.h>
#include "HudButton.h"

struct ClickViewpointHandler : public osgEarth::Util::Controls::ControlEventHandler
{
    ClickViewpointHandler(
        const IHudButton* button,
        const std::shared_ptr<ObserverList<IHudButtonObserver>>& observers):
        m_hudButton(button),m_observers(observers){}
private:
    const IHudButton* m_hudButton;
    std::shared_ptr<ObserverList<IHudButtonObserver>> m_observers;
    virtual void onClick(osgEarth::Util::Controls::Control* control)
    {
        // 控件可以晚于业务对象释放；只通过共享登记取得回调资格。
        const auto observers = m_observers;
        const auto button = m_hudButton;
        observers->Notify([button](IHudButtonObserver* observer)
        {
            observer->ButtonOnClick(button);
        });
    }
};

CHudButton::~CHudButton()
{
    CHudButton::PrepareForRemoval();
}

void CHudButton::PrepareForRemoval()
{
    m_pAllButtonObserver->Close();
    ImplHudNode<IHudButton>::PrepareForRemoval();
}

///初始化hud字体
bool CHudButton::SubObserver(IHudButtonObserver *pObserver)
{
    return m_pAllButtonObserver->Add(pObserver,false);
}

bool CHudButton::UnSubObserver(IHudButtonObserver *pObserver)
{
    return m_pAllButtonObserver->Remove(pObserver);
}

void CHudButton::InitNode()
{
    ImplHudNode<IHudButton>::InitNode();
    m_stColor.fR  = 1.f;
    m_pButtonControl = new osgEarth::Controls::ButtonControl;
    m_pButtonControl->setEncoding(osgText::String::ENCODING_UTF8);

    m_pButtonControl->setForeColor(m_stColor.fR,m_stColor.fG,m_stColor.fB,m_stColor.fA);
    m_pButtonControl->setFontSize(m_nFontSize);
    m_pButtonControl->setHaloColor(osg::Vec4(m_stOutLineColor.fR,m_stOutLineColor.fG,m_stOutLineColor.fB,m_stOutLineColor.fA));
    m_pButtonControl->addEventHandler(
        new ClickViewpointHandler(this,m_pAllButtonObserver));

    SetControlNode(m_pButtonControl.get());
}

/// 更新节点
void CHudButton::FrameCall()
{
    if(m_bFontChanged)
    {
        m_pButtonControl->setFont(m_pSceneGraph->ResouceLoader()->LoadFont(m_sFont));
        m_bFontChanged=false;
    }

    if(m_bFontSizeChanged)
    {
        m_pButtonControl->setFontSize(m_nFontSize);
        m_bFontSizeChanged=false;
    }

    if(m_bTextChanged)
    {
        m_pButtonControl->setText(m_sText);
        m_bTextChanged=false;
    }

    if(m_bColorChanged)
    {
        m_pButtonControl->setForeColor(osg::Vec4(m_stColor.fR,m_stColor.fG,m_stColor.fB,m_stColor.fA));
        m_bColorChanged=false;
    }

    if(m_bOutColorChanged)
    {
        m_pButtonControl->setHaloColor(osg::Vec4(m_stOutLineColor.fR,m_stOutLineColor.fG,m_stOutLineColor.fB,m_stOutLineColor.fA));
        m_bOutColorChanged=false;
    }

    ImplHudNode<IHudButton>::FrameCall();
}

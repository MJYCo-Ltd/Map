#ifndef CHUDBUTTON_H
#define CHUDBUTTON_H
#include <Plot/Hud/IHudButton.h>
#include <Inner/ImplHudNode.hpp>
#include <Inner/ThreadSafety/ObserverList.h>

class CHudButton:public ImplHudNode<IHudButton>
{
    friend struct ClickViewpointHandler;
public:
    CONSTRUCTOR(CHudButton,ImplHudNode<IHudButton>)
    ~CHudButton() override;
    void PrepareForRemoval() override;
    virtual bool SubObserver(IHudButtonObserver* pObserver);
    virtual bool UnSubObserver(IHudButtonObserver* pObserver);
protected:
    void InitNode();
    void FrameCall();
    void FontSizeChanged()SET_TRUE_NODE_UPDATE(m_bFontSizeChanged)
    void TextChanged()SET_TRUE_NODE_UPDATE(m_bTextChanged)
    void FontChanged()SET_TRUE_NODE_UPDATE(m_bFontChanged)
    void ColorChanged()SET_TRUE_NODE_UPDATE(m_bColorChanged)
    void OutColorChanged()SET_TRUE_NODE_UPDATE(m_bOutColorChanged)
protected:
    osg::observer_ptr<osgEarth::Controls::ButtonControl> m_pButtonControl;
    bool m_bFontSizeChanged{false};
    bool m_bTextChanged{false};
    bool m_bFontChanged{false};
    bool m_bColorChanged{false};
    bool m_bOutColorChanged{false};
    std::shared_ptr<ObserverList<IHudButtonObserver>> m_pAllButtonObserver{
        std::make_shared<ObserverList<IHudButtonObserver>>()};
};

#endif // CHUDBUTTON_H

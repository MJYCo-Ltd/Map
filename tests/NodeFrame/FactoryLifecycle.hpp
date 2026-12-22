// 在全局作用域、Scene 和 Check 定义之后包含本测试头。
#include <QCoreApplication>
#include <QEvent>
#include <QThread>
#include <Plot/Map/IMapSceneNode.h>
#include <Inner/ImplMapSceneGeometry.hpp>
#include <Inner/Common/ImplSceneVisualGroup.hpp>
#include <Plot/Common/ISceneVisualGroup.h>
#include "Plot/Hud/HudButton.h"
#include "Plot/Hud/HudLayout.h"
#include <osgGA/GUIEventAdapter>
#include <osgViewer/View>

namespace
{
struct FactoryNodeState
{
    unsigned calls{};
    unsigned prepared{};
    unsigned destroyed{};
    int id{};
    std::vector<int>* events{};
    QThread* destructionThread{};
};

class FactoryLifecycleNode final:public ImplSceneGroup<ISceneGroup>
{
public:
    FactoryLifecycleNode(ISceneGraph* scene,FactoryNodeState& state):
        ImplSceneGroup<ISceneGroup>(scene),m_state(state)
    {
    }

    ~FactoryLifecycleNode() override
    {
        ++m_state.destroyed;
        m_state.destructionThread = QThread::currentThread();
        Check(m_state.prepared == 1,"factory must prepare each node exactly once");
        if(m_state.events != nullptr)
        {
            m_state.events->push_back(-m_state.id);
        }
    }

    void PrepareForRemoval() override
    {
        ++m_state.prepared;
        if(m_state.events != nullptr)
        {
            m_state.events->push_back(m_state.id);
        }
        ImplSceneGroup<ISceneGroup>::PrepareForRemoval();
    }

    void UpdateNodeFrame() override
    {
        ++m_state.calls;
        if(collectDuringFrame != nullptr)
        {
            collectDuringFrame->DeleteNoUseSceneNode();
            Check(m_state.destroyed == 0 && m_state.prepared == 0,
                "executing callback must survive retirement without removal");
        }
    }

    CMapNodeFactory* collectDuringFrame{};

private:
    FactoryNodeState& m_state;
};

struct FactoryLabelState
{
    unsigned detached{};
    unsigned destroyed{};
    unsigned calls{};
};

// 仅统计通知，绑定、解绑和帧更新均调用真实标签实现。
class FactoryLifecycleLabel final:public CSceneLabel
{
public:
    FactoryLifecycleLabel(ISceneGraph* scene,FactoryLabelState& state):
        CSceneLabel(scene),m_state(state){}

    ~FactoryLifecycleLabel() override { ++m_state.destroyed; }

    void AttachNodeRemoved(IOsgSceneNode* host) override
    {
        ++m_state.detached;
        CSceneLabel::AttachNodeRemoved(host);
    }

protected:
    void UpdateNodeFrame() override
    {
        ++m_state.calls;
        CSceneLabel::UpdateNodeFrame();
    }

private:
    FactoryLabelState& m_state;
};

void TestFactoryAttachNotifications()
{
    struct Attach final:ISceneNodeAttach
    {
        IOsgSceneNode* host{};
        ISceneNodeAttach* next{};
        unsigned calls{};
        bool rebound{};

        void OnNotification()
        {
            ++calls;
            host->RemoveAttach(this);
            if(next != nullptr)
            {
                host->RemoveAttach(next);
                rebound = host->BindAttach(next);
            }
        }

        void NodeVisibleChanged(bool) override {OnNotification();}
        void AddIntoParent(osg::Group*) override {OnNotification();}
        void DelFromParent(osg::Group*) override {OnNotification();}
        void AttachNodeRemoved(IOsgSceneNode*) override {OnNotification();}
    };

    for(unsigned mode = 0;mode < 4;++mode)
    {
        Scene scene;
        Attach first,next,last;
        CMapNodeFactory factory(&scene);
        auto host = new CSceneLabel(&scene);
        factory.InsertNode(host);
        host->SetCanDelete(false);
        first.host = next.host = last.host = host;
        first.next = &next;
        Check(host->BindAttach(&first) && host->BindAttach(&next) &&
              host->BindAttach(&last),"attach registration must preserve insertion order");
        const auto lifetime = host->GetLifetime();
        osg::ref_ptr<osg::Group> parent = new osg::Group;
        const auto dispatch = [&]()
        {
            if(mode == 0)
                host->SetVisible(!host->IsVisible());
            else if(mode == 1)
                host->AddToGroup(parent.get());
            else if(mode == 2)
                host->DelFromGroup(parent.get());
            else
                host->PrepareForRemoval();
        };

        dispatch();
        Check(first.calls == 1 && next.calls == 0 && last.calls == 1,
            "attach callbacks must safely remove self and cancel the next old registration");
        if(mode == 3)
        {
            Check(!first.rebound && lifetime.expired() && !host->BindAttach(&next),
                "removal must invalidate lifetime and reject callback rebinding");
            dispatch();
            Check(first.calls == 1 && next.calls == 0 && last.calls == 1,
                "repeated removal must not notify detached observers again");
        }
        else
        {
            Check(first.rebound,"normal attach dispatch must allow a new registration");
            dispatch();
            Check(first.calls == 1 && next.calls == 1 && last.calls == 1,
                "same-address rebinding must receive only a subsequent notification");
        }
    }
}

void TestFactoryLabelLifecycle()
{
    Scene scene;
    {
        FactoryNodeState hostState;
        FactoryNodeState replacementState;
        FactoryLabelState labelState;
        CMapNodeFactory factory(&scene);
        auto host = new FactoryLifecycleNode(&scene,hostState);
        auto label = new FactoryLifecycleLabel(&scene,labelState);
        factory.InsertNode(host);
        factory.InsertNode(label);
        label->SetCanDelete(false);
        Check(label->SetAttachNode(host),"real label must bind to factory group");
        scene.renderer.UpdateRender();
        for(unsigned i = 0;i < 4;++i)
        {
            factory.DeleteNoUseSceneNode();
        }
        const auto calls = labelState.calls;
        scene.renderer.SubMessage(host);
        scene.renderer.SubMessage(label);
        factory.DeleteNoUseSceneNode();
        Check(hostState.destroyed == 1 && labelState.detached == 1,
            "host collection must notify and detach its surviving label once");
        scene.renderer.UpdateRender();
        Check(hostState.calls == 0 && labelState.calls == calls + 1,
            "queued host must be cancelled while its detached label remains usable");

        auto replacement = new FactoryLifecycleNode(&scene,replacementState);
        factory.InsertNode(replacement);
        replacement->SetCanDelete(false);
        Check(label->SetAttachNode(replacement) && label->SetAttachNode(replacement),
            "detached label must support rebinding and repeated binding");
        replacement->SetVisible(false);
        Check(!replacement->IsVisible() && label->GetOsgNode()->getNodeMask() != 0,
            "replacement host visibility must defer attached label OSG mutation");
        scene.renderer.UpdateRender();
        Check(label->GetOsgNode()->getNodeMask() == 0,
            "replacement host must propagate visibility to rebound label");
        Check(label->DisAttachNode(replacement) && !label->DisAttachNode(replacement),
            "explicit label removal must succeed exactly once");
        Check(label->SetAttachNode(replacement),"label must bind again after explicit removal");
        scene.renderer.UpdateRender();
        replacement->SetCanDelete(true);
        for(unsigned i = 0;i < 5;++i)
        {
            factory.DeleteNoUseSceneNode();
        }
        factory.DeleteNoUseSceneNode();
        Check(replacementState.destroyed == 1 && labelState.detached == 2,
            "rebound host collection must detach once without duplicate notifications");
        scene.renderer.UpdateRender();
    }
    scene.renderer.UpdateRender();

    {
        FactoryNodeState hostState;
        FactoryLabelState labelState;
        FactoryLabelState replacementState;
        CMapNodeFactory factory(&scene);
        auto host = new FactoryLifecycleNode(&scene,hostState);
        auto label = new FactoryLifecycleLabel(&scene,labelState);
        factory.InsertNode(host);
        factory.InsertNode(label);
        host->SetCanDelete(false);
        Check(label->SetAttachNode(host),"collectible label must bind to surviving host");
        scene.renderer.UpdateRender();
        for(unsigned i = 0;i < 4;++i)
        {
            factory.DeleteNoUseSceneNode();
        }
        const auto calls = labelState.calls;
        scene.renderer.SubMessage(label);
        factory.DeleteNoUseSceneNode();
        Check(labelState.destroyed == 1 && hostState.destroyed == 0,
            "factory must release the label before its protected host");
        scene.renderer.UpdateRender();
        Check(labelState.calls == calls,"released label must not execute its queued callback");
        host->SetVisible(false);
        host->SetVisible(true);

        auto replacement = new FactoryLifecycleLabel(&scene,replacementState);
        factory.InsertNode(replacement);
        replacement->SetCanDelete(false);
        Check(replacement->SetAttachNode(host),"surviving host must accept another real label");
        host->SetVisible(false);
        Check(!host->IsVisible() && replacement->GetOsgNode()->getNodeMask() != 0,
            "host visibility must defer attached label OSG mutation");
        scene.renderer.UpdateRender();
        Check(replacement->GetOsgNode()->getNodeMask() == 0,
            "host must remain usable after its original label was released");
        Check(replacement->DisAttachNode(host) && !replacement->DisAttachNode(host),
            "replacement binding must have no duplicate removal");
        scene.renderer.UpdateRender();
    }
    scene.renderer.UpdateRender();
}

class FactoryMapGeometry final:public ImplMapSceneGeometry<IMapSceneNode>
{
public:
    explicit FactoryMapGeometry(ISceneGraph* scene):ImplMapSceneGeometry<IMapSceneNode>(scene){}
    void Bind(IGeometry* geometry) { SetGeometry(geometry); }
};

void TestFactoryMapGeometryLifecycle()
{
    Scene scene;
    CMapNodeFactory factory(&scene);
    auto geometry = new GeometryNode(&scene);
    auto wrapper = new FactoryMapGeometry(&scene);
    factory.InsertNode(geometry);
    factory.InsertNode(wrapper);
    geometry->SetCanDelete(false);
    wrapper->Bind(geometry);
    Check(geometry->Converter() == wrapper,"map wrapper must install its real point converter");
    auto lifetime = wrapper->GetLifetime();
    // 先应用挂接操作，但不调用需要真实地图的转换。
    scene.renderer.UpdateRender();
    for(unsigned i = 0; i != 6; ++i) factory.DeleteNoUseSceneNode();
    Check(lifetime.expired(),"factory must collect outer map wrapper while inner geometry survives");
    const bool detached = geometry->Converter() == nullptr;
    Check(detached,"outer map wrapper retirement must clear the surviving geometry converter");
    // 旧版红灯时主动解除悬空回调，后续用例仍可运行而不依赖 UAF 崩溃。
    if(!detached) geometry->SetDealPoint(nullptr);
    geometry->AddPoint(ScenePos{1,2,3});
    scene.renderer.UpdateRender();
    Check(geometry->Vertices()->size() == 1 && geometry->Vertices()->at(0).x() == 1,
        "surviving inner geometry must remain usable after outer wrapper collection");

    struct OwnedConverter final:public DealPoint
    {
        bool Conversion(const std::vector<ScenePos>& source,std::vector<ScenePos>& output) override
        {
            ++calls;
            output = source;
            return true;
        }
        unsigned calls{};
    } ownedConverter;
    auto formerWrapper = new FactoryMapGeometry(&scene);
    factory.InsertNode(formerWrapper);
    formerWrapper->Bind(geometry);
    Check(geometry->Converter() == formerWrapper,
        "new map wrapper must initially own the surviving geometry converter");
    auto formerLifetime = formerWrapper->GetLifetime();
    geometry->SetDealPoint(&ownedConverter);
    for(unsigned i = 0; i != 6; ++i) factory.DeleteNoUseSceneNode();
    Check(formerLifetime.expired() && geometry->Converter() == &ownedConverter,
        "retiring former wrapper must preserve a subsequently installed converter");
    geometry->NeedUpdate();
    scene.renderer.UpdateRender();
    Check(ownedConverter.calls != 0 && geometry->Vertices()->size() == 1 &&
        geometry->Vertices()->at(0).x() == 1,
        "replacement converter must remain active after former wrapper collection");
    geometry->SetDealPoint(nullptr);
}

// 只取得受保护基类成员的合法成员指针；不转换真实控件的动态类型。
struct HudControlAccess:public osgEarth::Controls::Control
{
    static auto Handlers() { return &HudControlAccess::_eventHandlers; }
    static auto Handle() { return &HudControlAccess::handle; }
};

struct HudButtonObserver final:public IHudButtonObserver
{
    void ButtonOnClick(const IHudButton*) override { ++calls; if(action) action(); }
    unsigned calls{};
    std::function<void()> action;
};

struct HudLayoutObserver final:public IHudLayoutMouseObserver
{
    void DoubleClick(const IHudLayout*) const override { ++calls; if(action) action(); }
    void Move(const IHudLayout*,const HudPos&,int,int) const override {}
    mutable unsigned calls{};
    std::function<void()> action;
};

template<class Observer,class Node,class Dispatch>
void TestHudObserverLifecycle(Node& node,Dispatch dispatch)
{
    Observer first,sentinel,replaced,late;
    Check(node.SubObserver(&first) && node.SubObserver(&sentinel) && node.SubObserver(&replaced),
        "real HUD node must accept distinct observers");
    Check(!node.SubObserver(&first),"HUD duplicate subscription must retain its false return contract");
    bool changed = false;
    first.action = [&] {
        if(changed) return;
        changed = true;
        Check(node.UnSubObserver(&replaced) && node.SubObserver(&replaced),
            "HUD callback must replace another subscription at the same address");
    };
    dispatch();
    const bool oldExcluded = replaced.calls == 0;
    Check(first.calls == 1 && sentinel.calls == 1 && oldExcluded,
        "HUD dispatch must exclude a replacement subscription from its old notification");
    dispatch();
    Check(replaced.calls == 1,"next HUD notification must reach the replacement exactly once");
    first.action = [&] { node.UnSubObserver(&sentinel); };
    const auto sentinelCalls = sentinel.calls;
    dispatch();
    Check(sentinel.calls == sentinelCalls,"HUD callback may cancel another observer before its turn");
    // 旧原地 list 派发先报告失败，不再执行会使其当前迭代器失效的自注销。
    if(oldExcluded)
    {
        first.action = [&] { Check(node.UnSubObserver(&first),"HUD observer may unsubscribe itself"); };
        dispatch();
        const auto selfCalls = first.calls;
        dispatch();
        Check(first.calls == selfCalls,"self-unsubscribed HUD observer must stay detached");
    }
    node.UnSubObserver(&first);
    node.UnSubObserver(&sentinel);
    node.UnSubObserver(&replaced);
    Check(node.SubObserver(&late),"HUD retirement must start with a live observer");
    Check(node.Retire(),"idle HUD callback must retire synchronously");
    node.PrepareForRemoval();
    Check(!node.SubObserver(&first),"retired HUD node must reject new subscriptions");
    dispatch();
    Check(late.calls == 0,"retained real OSG control must stop notifying a retired HUD node");
    node.UnSubObserver(&first);
    node.UnSubObserver(&late);
}

void TestFactoryHudObservers()
{
    Scene scene;
    CMapNodeFactory factory(&scene);
    auto button = new CHudButton(&scene);
    factory.InsertNode(button);
    osg::ref_ptr<osgEarth::Controls::Control> buttonControl =
        dynamic_cast<osgEarth::Controls::Control*>(button->GetRealNode());
    if(Check(buttonControl.valid(),"real HUD button must expose its OSG control"))
    {
        // 保留真正的生产点击处理器，退役时即使从控件解除仍可验证其失效。
        const auto handlers = buttonControl.get()->*HudControlAccess::Handlers();
        Check(!handlers.empty(),"real HUD button must register its production click handler");
        TestHudObserverLifecycle<HudButtonObserver>(*button,[&] {
            for(const auto& handler : handlers) handler->onClick(buttonControl.get());
        });
    }

    auto layout = new CHudLayout(&scene);
    factory.InsertNode(layout);
    layout->SetLayoutType(IHudLayout::LAYOUT_VERTICAL);
    scene.renderer.UpdateRender();
    osg::ref_ptr<osgEarth::Controls::Control> layoutControl =
        dynamic_cast<osgEarth::Controls::Control*>(layout->GetRealNode());
    if(Check(dynamic_cast<osgEarth::Controls::VBox*>(layoutControl.get()) != nullptr,
        "vertical HUD layout must create the real CVBox"))
    {
        osg::ref_ptr<osgViewer::View> view = new osgViewer::View;
        osgEarth::Controls::ControlContext context;
        context._view = view.get();
        context._vp = new osg::Viewport(0,0,100,100);
        view->getCamera()->setViewport(new osg::Viewport(0,0,100,100));
        osg::ref_ptr<osgGA::GUIEventAdapter> event = new osgGA::GUIEventAdapter;
        event->setEventType(osgGA::GUIEventAdapter::DOUBLECLICK);
        TestHudObserverLifecycle<HudLayoutObserver>(*layout,[&] {
            (layoutControl.get()->*HudControlAccess::Handle())(*event,*view,context);
        });

        auto draggingLayout = new CHudLayout(&scene);
        factory.InsertNode(draggingLayout);
        draggingLayout->SetLayoutType(IHudLayout::LAYOUT_VERTICAL);
        scene.renderer.UpdateRender();
        osg::ref_ptr<osgEarth::Controls::Control> draggingControl =
            dynamic_cast<osgEarth::Controls::Control*>(draggingLayout->GetRealNode());
        if(Check(dynamic_cast<osgEarth::Controls::VBox*>(draggingControl.get()) != nullptr,
            "dragging regression must use a second real vertical HUD layout"))
        {
            struct MoveObserver final:public IHudLayoutMouseObserver
            {
                void DoubleClick(const IHudLayout*) const override {}
                void Move(const IHudLayout*,const HudPos&,int,int) const override
                {
                    ++calls;
                    detached = layout->UnSubObserver(this);
                }
                CHudLayout* layout{};
                mutable unsigned calls{};
                mutable bool detached{};
            } moved;
            moved.layout = draggingLayout;
            Check(draggingLayout->SubObserver(&moved),"subscribe to real HUD drag notifications");
            event->setEventType(osgGA::GUIEventAdapter::PUSH);
            event->setButton(osgGA::GUIEventAdapter::LEFT_MOUSE_BUTTON);
            event->setButtonMask(osgGA::GUIEventAdapter::LEFT_MOUSE_BUTTON);
            event->setX(10.0f);
            event->setY(20.0f);
            (draggingControl.get()->*HudControlAccess::Handle())(*event,*view,context);
            event->setEventType(osgGA::GUIEventAdapter::FRAME);
            (draggingControl.get()->*HudControlAccess::Handle())(*event,*view,context);
            Check(moved.calls == 1 && moved.detached,
                "real HUD Move callback must support self-unsubscription without a window");
            (draggingControl.get()->*HudControlAccess::Handle())(*event,*view,context);
            Check(moved.calls == 1,"later drag frame must not notify the detached observer");
            Check(draggingLayout->SubObserver(&moved),"restore observer before retiring active drag");
            Check(draggingLayout->Retire(),"dragging HUD layout must retire its idle render callback");
            // 不发 RELEASE：PrepareForRemoval 必须解除仍在拖动的 CVBox。
            draggingLayout->PrepareForRemoval();
            (draggingControl.get()->*HudControlAccess::Handle())(*event,*view,context);
            Check(moved.calls == 1,"retained dragging CVBox must stop notifying after retirement");
            draggingLayout->UnSubObserver(&moved);
        }
    }
}

void TestFactoryNodeFactsAndGroups()
{
    Scene scene;
    {
        CMapNodeFactory firstFactory(&scene);
        CMapNodeFactory secondFactory(&scene);
        auto pickable = new CSceneLabel(&scene);
        firstFactory.InsertNode(pickable);
        pickable->SetCanPick(true);
        Check(static_cast<ISceneNode&>(*pickable).AsCommonSceneNode() ==
                static_cast<ICommonSceneNode*>(pickable),
            "public scene node conversion must return the common node interface");
        auto ordinary = new FactoryMapGeometry(&scene);
        firstFactory.InsertNode(ordinary);
        Check(static_cast<ISceneNode&>(*ordinary).AsCommonSceneNode() == nullptr,
            "non-common scene node conversion must remain null");
        Check(firstFactory.FindNodeByID(0) == nullptr,
            "factory lookup must not match an unassigned pick ID before the frame");
        scene.renderer.UpdateRender();
        const unsigned pickID = pickable->PickID();
        Check(pickID != 0 && firstFactory.FindNodeByID(pickID) == pickable,
            "factory must find the real pick ID after its frame commit");
        Check(secondFactory.FindNodeByID(pickID) == nullptr,
            "a different factory must not resolve another factory's pick ID");
        pickable->SetCanPick(false);
        scene.renderer.UpdateRender();
        Check(firstFactory.FindNodeByID(pickID) == nullptr,
            "factory lookup must stop finding a node after picking is disabled");
        pickable->SetCanPick(true);
        scene.renderer.UpdateRender();
        const unsigned retiredID = pickable->PickID();
        pickable->PrepareForRemoval();
        Check(retiredID != 0 && firstFactory.FindNodeByID(retiredID) == nullptr,
            "factory lookup must reject a node retired before collection");
        pickable->SetCanDelete(true);
        for(unsigned i = 0; i != 6; ++i)
        {
            firstFactory.DeleteNoUseSceneNode();
        }
        Check(firstFactory.FindNodeByID(retiredID) == nullptr,
            "factory lookup must remain clear after retired node collection");
    }
    scene.renderer.UpdateRender();

    {
        ImplSceneGroup<ISceneGroup> group(&scene);
        CSceneLabel existing(&scene);
        CSceneLabel added(&scene);
        group.AsOsgSceneNode()->Init();
        existing.AsOsgSceneNode()->Init();
        added.AsOsgSceneNode()->Init();
        group.AddSceneNode(&existing);
        group.OpenLight(true);
        scene.renderer.UpdateRender();
        Check((InstalledMask(existing) & LIGHTING_STATE) != 0,
            "group lighting must reach an existing common child");
        group.AddSceneNode(&added);
        scene.renderer.UpdateRender();
        Check((InstalledMask(added) & LIGHTING_STATE) != 0,
            "group lighting must reach a common child added after enabling");
        group.PrepareForRemoval();
    }

    {
        using VisualGroup = ImplSceneVisualGroup<ISceneVisualGroup>;
        VisualGroup first(&scene);
        VisualGroup second(&scene);
        CSceneLabel child(&scene);
        CSceneLabel secondChild(&scene);
        CSceneLabel shared(&scene);
        CSceneLabel outside(&scene);
        first.AsOsgSceneNode()->Init();
        second.AsOsgSceneNode()->Init();
        child.AsOsgSceneNode()->Init();
        secondChild.AsOsgSceneNode()->Init();
        shared.AsOsgSceneNode()->Init();
        outside.AsOsgSceneNode()->Init();
        ICommonSceneNode& childCommon = child;
        ICommonSceneNode& secondChildCommon = secondChild;
        ICommonSceneNode& sharedCommon = shared;
        ICommonSceneNode& outsideCommon = outside;
        childCommon.MergeStateSet(DEPTH_TEST_OFF);
        secondChildCommon.MergeStateSet(DEPTH_TEST_OFF);
        sharedCommon.MergeStateSet(DEPTH_TEST_OFF);
        outsideCommon.MergeStateSet(DEPTH_TEST_OFF);
        SceneViewPoint firstView;
        firstView.stPos.dX = 10;
        firstView.fDistance = 1000;
        SceneViewPoint secondView;
        secondView.stPos.dX = 20;
        secondView.fDistance = 2000;
        first.SetPosIsGeo(false);
        second.SetPosIsGeo(false);
        first.SetViewPoint(firstView);
        second.SetViewPoint(secondView);
        first.AddSceneNode(&child);
        second.AddSceneNode(&secondChild);
        first.AddSceneNode(&shared);
        second.AddSceneNode(&shared);
        scene.renderer.UpdateRender();
        first.AddSceneNode(&outside);
        first.RemoveSceneNode(&outside);
        scene.renderer.UpdateRender();
        auto outsideAfterCancelledMembership = outside.GetRealNode()->getStateSet();
        Check((outsideCommon.StateSet() & VISUAL_STATE) == 0 &&
            outsideAfterCancelledMembership != nullptr &&
            outsideAfterCancelledMembership->getTextureAttribute(
                1,osg::StateAttribute::TEXTURE) == nullptr,
            "same-frame visual add and removal must leave an outside child unchanged");

        auto state = child.GetRealNode()->getStateSet();
        auto secondState = secondChild.GetRealNode()->getStateSet();
        auto sharedState = shared.GetRealNode()->getStateSet();
        auto outsideState = outside.GetRealNode()->getStateSet();
        if(!Check(state != nullptr && secondState != nullptr && sharedState != nullptr &&
                outsideState != nullptr,
            "visual and ordinary nodes must retain nonzero shared StateSets"))
        {
            first.PrepareForRemoval();
            second.PrepareForRemoval();
            scene.renderer.UpdateRender();
            return;
        }
        auto firstTexture = dynamic_cast<osg::Texture*>(state->getTextureAttribute(
            1,osg::StateAttribute::TEXTURE));
        auto secondTexture = dynamic_cast<osg::Texture*>(secondState->getTextureAttribute(
            1,osg::StateAttribute::TEXTURE));
        auto depth = state->getUniform("depthTexture");
        auto view = state->getUniform("textureViewMatrix");
        auto projection = state->getUniform("textureProjMatrix");
        Check((childCommon.StateSet() & VISUAL_STATE) != 0 && firstTexture != nullptr &&
            depth != nullptr && view != nullptr && projection != nullptr,
            "visual group must install its complete private state on the common child");
        Check(secondTexture != nullptr && secondTexture != firstTexture &&
            secondState->getUniform("textureViewMatrix") != view &&
            secondState->getUniform("textureProjMatrix") != projection &&
            secondState->getUniform("depthTexture") != depth &&
            secondState->getUniform("hiddenColor") != state->getUniform("hiddenColor") &&
            secondState->getUniform("visibleColor") != state->getUniform("visibleColor"),
            "different visual groups must bind independent textures and uniforms");
        float firstFar = 0.f;
        float secondFar = 0.f;
        auto firstFarUniform = state->getUniform("fFar");
        auto secondFarUniform = secondState->getUniform("fFar");
        osg::Matrixf firstViewMatrix;
        osg::Matrixf secondViewMatrix;
        const bool haveFar = firstFarUniform != nullptr && secondFarUniform != nullptr &&
            firstFarUniform->get(firstFar) && secondFarUniform->get(secondFar);
        const bool haveView = view != nullptr &&
            view->get(firstViewMatrix) &&
            secondState->getUniform("textureViewMatrix") != nullptr &&
            secondState->getUniform("textureViewMatrix")->get(secondViewMatrix);
        Check(haveFar && firstFar != secondFar && haveView && firstViewMatrix != secondViewMatrix,
            "visual group uniforms must contain each group's distinct rendered parameters");
        Check(outsideState->getTextureAttribute(1,osg::StateAttribute::TEXTURE) == nullptr &&
            outsideState->getUniform("depthTexture") == nullptr &&
            (outsideCommon.StateSet() & VISUAL_STATE) == 0,
            "visual group must not mutate an ordinary child outside its membership");
        auto cached = scene.resources.GetOrCreateStateSet(childCommon.StateSet());
        if(Check(cached != nullptr,"visual child state must use a real cached state base"))
        {
            Check(cached->getTextureAttribute(1,osg::StateAttribute::TEXTURE) == nullptr &&
                cached->getUniform("depthTexture") == nullptr,
                "visual bindings must not pollute the shared resource StateSet cache");
        }
        second.RemoveSceneNode(&shared);
        scene.renderer.UpdateRender();
        sharedState = shared.GetRealNode()->getStateSet();
        Check(sharedState != nullptr &&
            sharedState->getTextureAttribute(1,osg::StateAttribute::TEXTURE) == firstTexture &&
            (sharedCommon.StateSet() & VISUAL_STATE) != 0,
            "removing the latest group must restore the previous group's binding");
        second.AddSceneNode(&shared);
        scene.renderer.UpdateRender();
        sharedState = shared.GetRealNode()->getStateSet();
        Check(sharedState != nullptr &&
            sharedState->getTextureAttribute(1,osg::StateAttribute::TEXTURE) == secondTexture,
            "last group to add a shared child must own its visual binding");
        first.RemoveSceneNode(&shared);
        scene.renderer.UpdateRender();
        sharedState = shared.GetRealNode()->getStateSet();
        Check(sharedState != nullptr &&
            sharedState->getTextureAttribute(1,osg::StateAttribute::TEXTURE) == secondTexture &&
            (sharedCommon.StateSet() & VISUAL_STATE) != 0,
            "removing an earlier group must keep the later group's binding active");
        child.SetCanPick(true);
        child.OpenLight(true);
        childCommon.MergeStateSet(BLEND_STATE);
        scene.renderer.UpdateRender();
        state = child.GetRealNode()->getStateSet();
        Check(state != nullptr && state->getUniform("depthTexture") != nullptr &&
            state->getUniform("depthTexture") == depth &&
            state->getTextureAttribute(1,osg::StateAttribute::TEXTURE) == firstTexture &&
            state->getRenderingHint() == osg::StateSet::TRANSPARENT_BIN &&
            child.PickID() != 0 &&
            (childCommon.StateSet() & (VISUAL_STATE | LIGHTING_STATE | BLEND_STATE)) ==
                (VISUAL_STATE | LIGHTING_STATE | BLEND_STATE),
            "pick, light and transparency changes must preserve first-group bindings");
        second.RemoveSceneNode(&shared);
        scene.renderer.UpdateRender();
        sharedState = shared.GetRealNode()->getStateSet();
        Check(sharedState != nullptr && (sharedCommon.StateSet() & VISUAL_STATE) == 0 &&
            sharedState->getTextureAttribute(1,osg::StateAttribute::TEXTURE) == nullptr &&
            sharedState->getUniform("depthTexture") == nullptr,
            "last visual removal must clear all private bindings after the frame");
        const unsigned retainedPickID = child.PickID();
        first.PrepareForRemoval();
        scene.renderer.UpdateRender();
        auto childStateAfterFirstRemoval = child.GetRealNode()->getStateSet();
        auto cachedAfterFirstRemoval = scene.resources.GetOrCreateStateSet(childCommon.StateSet());
        auto outsideBaseState = scene.resources.GetOrCreateStateSet(outsideCommon.StateSet());
        Check(child.PickID() == retainedPickID && retainedPickID != 0 &&
            (childCommon.StateSet() & (LIGHTING_STATE | BLEND_STATE | DEPTH_TEST_OFF)) ==
                (LIGHTING_STATE | BLEND_STATE | DEPTH_TEST_OFF) &&
            (childCommon.StateSet() & VISUAL_STATE) == 0 &&
            childStateAfterFirstRemoval != nullptr && cachedAfterFirstRemoval != nullptr &&
            childStateAfterFirstRemoval == cachedAfterFirstRemoval,
            "first group prepare must preserve child pick and common light blend depth in its cached state");
        auto secondStateAfterFirstRemoval = secondChild.GetRealNode()->getStateSet();
        Check(secondStateAfterFirstRemoval != nullptr &&
            secondStateAfterFirstRemoval->getTextureAttribute(
                1,osg::StateAttribute::TEXTURE) == secondTexture &&
            (secondChildCommon.StateSet() & VISUAL_STATE) != 0,
            "first group removal must not disturb the still-active second group");
        second.PrepareForRemoval();
        scene.renderer.UpdateRender();
        auto childStateAfterRemoval = child.GetRealNode()->getStateSet();
        auto secondStateAfterRemoval = secondChild.GetRealNode()->getStateSet();
        auto secondBaseState = scene.resources.GetOrCreateStateSet(secondChildCommon.StateSet());
        Check((childCommon.StateSet() & VISUAL_STATE) == 0 &&
            (secondChildCommon.StateSet() & VISUAL_STATE) == 0 &&
            (childStateAfterRemoval == nullptr ||
                childStateAfterRemoval->getUniform("depthTexture") == nullptr) &&
            (secondStateAfterRemoval == nullptr ||
                secondStateAfterRemoval->getUniform("depthTexture") == nullptr),
            "visual group removal must clear attached children before group destruction");
        Check(outsideBaseState != nullptr && secondBaseState != nullptr &&
            outside.GetRealNode()->getStateSet() == outsideBaseState &&
            secondChild.GetRealNode()->getStateSet() == secondBaseState &&
            outsideBaseState == secondBaseState,
            "outside and detached second-group children must share the same nonvisual cache state");
    }

    {
        using VisualGroup = ImplSceneVisualGroup<ISceneVisualGroup>;
        CSceneLabel survivor(&scene);
        survivor.AsOsgSceneNode()->Init();
        ICommonSceneNode& survivorCommon = survivor;
        survivorCommon.MergeStateSet(DEPTH_TEST_OFF);
        const auto baseState = scene.resources.GetOrCreateStateSet(survivorCommon.StateSet());
        scene.renderer.UpdateRender();
        {
            VisualGroup passive(&scene);
            passive.AsOsgSceneNode()->Init();
            Check(passive.AddSceneNode(&survivor),
                "passive-destruction visual group must accept a common child");
            scene.renderer.UpdateRender();
            Check((survivorCommon.StateSet() & VISUAL_STATE) != 0,
                "passive-destruction child must receive visual state before group destruction");
        }
        scene.renderer.UpdateRender();
        const auto survivorStateAfterDestruction = survivor.GetRealNode()->getStateSet();
        Check((survivorCommon.StateSet() & VISUAL_STATE) == 0 && baseState != nullptr &&
            survivorStateAfterDestruction == baseState &&
            survivorStateAfterDestruction->getTextureAttribute(
                1,osg::StateAttribute::TEXTURE) == nullptr &&
            survivorStateAfterDestruction->getUniform("depthTexture") == nullptr,
            "passive group destruction must restore the child's cached base state");
    }
}

void TestFactoryGroupConsistency()
{
    Scene scene;
    ImplSceneGroup<ISceneGroup> a(&scene), b(&scene);
    ImplSceneVisualGroup<ISceneVisualGroup> c(&scene);
    CSceneLabel child(&scene), attached(&scene);
    for(auto node : {static_cast<ISceneNode*>(&a),static_cast<ISceneNode*>(&b),
                     static_cast<ISceneNode*>(&c),static_cast<ISceneNode*>(&child),
                     static_cast<ISceneNode*>(&attached)}) node->AsOsgSceneNode()->Init();
    Check(!a.AddSceneNode(&a) && a.AddSceneNode(&b) && b.AddSceneNode(&c) &&
          !c.AddSceneNode(&a) && !b.AddSceneNode(&a) && a.AddSceneNode(&c),
          "groups must reject self and long cycles while preserving multiple-parent DAGs");

    struct Reenter final:ISceneNodeAttach
    {
        ISceneGroup* group{};
        ISceneNode* child{};
        bool removeOnAdd{},addOnRemove{};
        bool result{};
        void AddIntoParent(osg::Group*) override
        {
            if(std::exchange(removeOnAdd,false)) result = group->RemoveSceneNode(child);
        }
        void DelFromParent(osg::Group*) override
        {
            if(std::exchange(addOnRemove,false)) result = group->AddSceneNode(child);
        }
    } reenter;
    reenter.group = &a;
    reenter.child = &child;
    child.BindAttach(&reenter);
    Check(attached.SetAttachNode(&child),"real attached label must bind before group reentry");
    reenter.removeOnAdd = true;
    Check(!a.AddSceneNode(&child) && reenter.result,
          "AddIntoParent removal must revoke the committed original membership");
    scene.renderer.UpdateRender();
    Check(!a.GetOsgNode()->asGroup()->containsNode(child.GetRealNode()) &&
          !a.GetOsgNode()->asGroup()->containsNode(attached.GetRealNode()),
          "reentrant removal must leave neither host nor attached label in the group");
    Check(a.AddSceneNode(&child),"group must support adding after reentrant removal");
    reenter.addOnRemove = true;
    reenter.result = false;
    Check(a.RemoveSceneNode(&child) && reenter.result,
          "DelFromParent readdition must preserve the new membership");
    scene.renderer.UpdateRender();
    Check(a.GetOsgNode()->asGroup()->containsNode(child.GetRealNode()) &&
          a.GetOsgNode()->asGroup()->containsNode(attached.GetRealNode()),
          "old removal notifications must not detach a readded label");
    child.RemoveAttach(&reenter);

    struct Visibility final:ISceneNodeAttach
    {
        ISceneNode* host{};
        bool armed{true};
        void NodeVisibleChanged(bool visible) override
        {
            if(!visible && std::exchange(armed,false)) host->SetVisible(true);
        }
    } visibility;
    attached.DisAttachNode(&child);
    visibility.host = &child;
    child.BindAttach(&visibility);
    attached.SetAttachNode(&child);
    child.SetVisible(false);
    Check(child.IsVisible() && attached.IsVisible(),
          "reentrant visible request must win over the interrupted old notification");
    child.RemoveAttach(&visibility);
    attached.DisAttachNode(&child);
    child.SetVisible(false);
    Check(attached.SetAttachNode(&child) && !attached.IsVisible(),
          "binding to an already hidden host must synchronize visibility immediately");

    struct BlockedVisible final:ISceneNodeAttach
    {
        std::mutex mutex;
        std::condition_variable changed;
        bool entered{},release{};
        void NodeVisibleChanged(bool visible) override
        {
            if(visible) return;
            std::unique_lock<std::mutex> lock(mutex);
            entered = true;
            changed.notify_all();
            changed.wait(lock,[this] {return release;});
        }
    } blockedVisible;
    attached.DisAttachNode(&child);
    child.SetVisible(true);
    child.BindAttach(&blockedVisible);
    attached.SetAttachNode(&child);
    std::thread visible([&] {child.SetVisible(false);});
    {
        std::unique_lock<std::mutex> lock(blockedVisible.mutex);
        blockedVisible.changed.wait(lock,[&] {return blockedVisible.entered;});
    }
    child.SetVisible(true);
    {
        std::lock_guard<std::mutex> lock(blockedVisible.mutex);
        blockedVisible.release = true;
    }
    blockedVisible.changed.notify_all();
    visible.join();
    Check(child.IsVisible() && attached.IsVisible(),
          "an older blocked visibility notification must not overwrite the concurrent latest value");
    scene.renderer.UpdateRender();
    Check(attached.GetOsgNode()->getNodeMask() != 0,
          "the latest concurrent attachment visibility must reach the real label frame");
    child.RemoveAttach(&blockedVisible);

    alignas(CSceneLabel) unsigned char storage[sizeof(CSceneLabel)];
    auto reused = new(storage) CSceneLabel(&scene);
    reused->AsOsgSceneNode()->Init();
    Check(c.AddSceneNode(reused),"first instance at a reused address must register");
    reused->~CSceneLabel();
    reused = new(storage) CSceneLabel(&scene);
    reused->AsOsgSceneNode()->Init();
    Check(c.AddSceneNode(reused),"new lifetime at the same address must register independently");
    reused->~CSceneLabel();

    struct BlockedLight final:CSceneLabel
    {
        explicit BlockedLight(ISceneGraph* scene):CSceneLabel(scene){}
        std::mutex mutex;
        std::condition_variable changed;
        bool entered{},release{};
        void NotifyLightChanged(bool open) override
        {
            if(!open) return;
            std::unique_lock<std::mutex> lock(mutex);
            entered = true;
            changed.notify_all();
            changed.wait(lock,[this] {return release;});
        }
    } blocked(&scene);
    blocked.AsOsgSceneNode()->Init();
    a.AddSceneNode(&blocked);
    std::thread light([&] {a.OpenLight(true);});
    {
        std::unique_lock<std::mutex> lock(blocked.mutex);
        blocked.changed.wait(lock,[&] {return blocked.entered;});
    }
    a.OpenLight(false);
    Check(a.RemoveSceneNode(&child) && a.AddSceneNode(&child),
          "owner-thread membership changes must remain usable during cross-thread light dispatch");
    bool wrongThreadAdded = true;
    std::thread wrongThread([&] {wrongThreadAdded = c.AddSceneNode(&child);});
    wrongThread.join();
    Check(!wrongThreadAdded,"group structure must reject mutation from another thread");
    {
        std::lock_guard<std::mutex> lock(blocked.mutex);
        blocked.release = true;
    }
    blocked.changed.notify_all();
    light.join();
    Check(!a.IsOpenLight() && !blocked.IsOpenLight() && !child.IsOpenLight() &&
          !b.IsOpenLight() && !c.IsOpenLight(),
          "concurrent light propagation must converge all real DAG members to the latest request");
    reenter.addOnRemove = true;
    reenter.result = true;
    child.BindAttach(&reenter);
    a.PrepareForRemoval();
    Check(!a.AddSceneNode(&child) && !reenter.result,
          "retiring groups must reject membership readdition from removal callbacks");
    child.RemoveAttach(&reenter);
    b.PrepareForRemoval();
    c.PrepareForRemoval();
    scene.renderer.UpdateRender();
}

void TestFactoryLifecycle()
{
    TestFactoryGroupConsistency();
    TestFactoryNodeFactsAndGroups();
    TestFactoryHudObservers();
    TestFactoryAttachNotifications();
    TestFactoryLabelLifecycle();
    TestFactoryMapGeometryLifecycle();
    Scene scene;

    {
        FactoryNodeState state;
        CMapNodeFactory factory(&scene);
        auto node = new FactoryLifecycleNode(&scene,state);
        factory.InsertNode(node);
        factory.InsertNode(node);
        for(unsigned i = 0;i < 4;++i)
        {
            factory.DeleteNoUseSceneNode();
        }
        Check(state.destroyed == 0,"four idle checks must retain the node");

        osg::ref_ptr<osg::Group> parent = new osg::Group;
        parent->addChild(node->GetRealNode());
        factory.DeleteNoUseSceneNode();
        Check(state.destroyed == 0,"reattachment on the fifth check must cancel collection");
        parent->removeChild(node->GetRealNode());
        for(unsigned i = 0;i < 4;++i)
        {
            factory.DeleteNoUseSceneNode();
        }
        node->SetCanDelete(false);
        factory.DeleteNoUseSceneNode();
        Check(state.destroyed == 0,"disabling deletion on the fifth check must cancel collection");
        node->SetCanDelete(true);
        for(unsigned i = 0;i < 4;++i)
        {
            factory.DeleteNoUseSceneNode();
        }
        Check(state.destroyed == 0,"renewed idle period must receive four full checks");
        factory.DeleteNoUseSceneNode();
        Check(state.prepared == 1 && state.destroyed == 1,
            "renewed idle node must be prepared and destroyed once on its fifth check");
    }

    {
        FactoryNodeState state;
        CMapNodeFactory factory(&scene);
        auto node = new FactoryLifecycleNode(&scene,state);
        factory.InsertNode(node);
        for(unsigned i = 0;i < 4;++i)
        {
            factory.DeleteNoUseSceneNode();
        }
        scene.renderer.SubMessage(node);
        factory.DeleteNoUseSceneNode();
        Check(state.destroyed == 1,"queued callback must not prevent safe collection");
        scene.renderer.UpdateRender();
        Check(state.calls == 0,"retirement must cancel queued callbacks");
    }

    {
        FactoryNodeState state;
        CMapNodeFactory factory(&scene);
        auto node = new FactoryLifecycleNode(&scene,state);
        factory.InsertNode(node);
        for(unsigned i = 0;i < 4;++i)
        {
            factory.DeleteNoUseSceneNode();
        }
        node->collectDuringFrame = &factory;
        scene.renderer.SubMessage(node);
        scene.renderer.UpdateRender();
        Check(state.calls == 1 && state.destroyed == 0,
            "collection inside a callback must defer destruction past dispatch");
        scene.renderer.SubMessage(node);
        scene.renderer.UpdateRender();
        Check(state.calls == 1,"a retired live node must reject further callbacks");
        factory.DeleteNoUseSceneNode();
        Check(state.prepared == 1 && state.destroyed == 1,
            "a subsequent owner collection must release the completed callback");
    }

    {
        FactoryNodeState state;
        CMapNodeFactory factory(&scene);
        auto node = new FactoryLifecycleNode(&scene,state);
        factory.InsertNode(node);
        for(unsigned i = 0;i < 4;++i)
        {
            factory.DeleteNoUseSceneNode();
        }

        std::thread worker([&factory]()
        {
            factory.DeleteNoUseSceneNode();
        });
        worker.join();
        Check(state.prepared == 0 && state.destroyed == 0,
            "worker collection must remain queued until owner event processing");
        QCoreApplication::sendPostedEvents(&factory,QEvent::MetaCall);
        Check(state.prepared == 1 && state.destroyed == 1 &&
            state.destructionThread == factory.thread(),
            "queued collection must prepare and destroy on the owner thread");
    }

    {
        FactoryNodeState state;
        QThread* owner = QThread::currentThread();
        {
            CMapNodeFactory factory(&scene);
            auto node = new FactoryLifecycleNode(&scene,state);
            factory.InsertNode(node);
            for(unsigned i = 0;i < 4;++i)
            {
                factory.DeleteNoUseSceneNode();
            }

            std::thread worker([&factory]()
            {
                factory.DeleteNoUseSceneNode();
            });
            worker.join();
            Check(state.destroyed == 0,
                "pending worker collection must not destroy before factory shutdown");
        }
        Check(state.prepared == 1 && state.destroyed == 1 &&
            state.destructionThread == owner,
            "shutdown must release the node while its queued collection is pending");
        QCoreApplication::sendPostedEvents(nullptr,QEvent::MetaCall);
        Check(state.prepared == 1 && state.destroyed == 1,
            "destroyed factory context must cancel pending collection safely");
        scene.renderer.UpdateRender();
    }

    FactoryNodeState first;
    FactoryNodeState second;
    std::vector<int> events;
    first.id = 1;
    second.id = 2;
    first.events = second.events = &events;
    {
        CMapNodeFactory factory(&scene);
        auto firstNode = new FactoryLifecycleNode(&scene,first);
        auto secondNode = new FactoryLifecycleNode(&scene,second);
        factory.InsertNode(firstNode);
        factory.InsertNode(secondNode);
        firstNode->SetCanDelete(false);
        secondNode->SetCanDelete(false);
        scene.renderer.SubMessage(firstNode);
        scene.renderer.SubMessage(secondNode);
    }
    Check(first.destroyed == 1 && second.destroyed == 1,
        "factory shutdown must destroy all owned nodes regardless of idle policy");
    Check(events.size() == 4 && events[0] == 1 && events[1] == 2 &&
        events[2] == -1 && events[3] == -2,
        "shutdown must prepare all nodes before destroying any node");
    scene.renderer.UpdateRender();
    Check(first.calls == 0 && second.calls == 0,
        "factory shutdown must cancel all remaining callbacks");
}
}

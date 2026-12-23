#include <iostream>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <functional>
#include <map>
#include <mutex>
#include <new>
#include <set>
#include <string>
#include <thread>
#include <type_traits>
#include <vector>
#include <QApplication>
#include <QDebug>
#include <QDir>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QTemporaryDir>
#include <QFile>
#include <osg/Depth>
#include <osg/CullFace>
#include <osg/Geometry>
#include <osg/MatrixTransform>
#include <osg/PolygonMode>
#include <osg/StateSet>
#include <osg/Uniform>

#include <Ability/IFlatAbility.h>
#include <Ability/IFlashAbility.h>

#include <Inner/Common/ImplSceneFlashGroup.hpp>
#include <Inner/Common/ImplSceneLodGroup.hpp>
#include <Plot/Common/ISceneFlashGroup.h>
#include <Plot/Common/ISceneLodGroup.h>
#include "Plot/PlotManager/MapNodeFactory.h"
#include "Plot/SceneShape/DrawShape/SceneSCone.h"
#include <Inner/ImplSceneGeometry.hpp>
#include <Plot/SceneShape/IPoint.h>
#include "Plot/SceneShape/DrawShape/SceneImage.h"
#include "Plot/SceneShape/DrawShape/SceneLabel.h"
#include "SceneCore/SceneGraph/ResourceLod.h"
#include "SceneCore/MyNotify.h"

bool TestSceneLifecycle();
bool TestResourceCache();
bool TestMapSwitch();
bool TestPlugins();
bool TestQuickLifecycle();
bool CheckCurrentOpenGLCompatibility(bool requireQuick33);
bool BootstrapQtSoftwareOpenGL();

namespace
{
unsigned failures = 0;

bool Check(bool condition,const char* message)
{
    if(!condition)
    {
        ++failures;
        std::cerr << "FAIL: " << message << std::endl;
    }
    return condition;
}

// 使用真实资源实现，仅注入可控图片并统计状态请求。
class Resources final:public CResourceLod
{
public:
    Resources()
    {
        InitPath("Data/");
        for(const auto& name : {"one","two"})
        {
            osg::ref_ptr<osg::Geometry> geometry = new osg::Geometry;
            osg::ref_ptr<osg::Vec3Array> vertices = new osg::Vec3Array;
            vertices->push_back(osg::Vec3(-1,-1,0));
            vertices->push_back(osg::Vec3(-1,1,0));
            vertices->push_back(osg::Vec3(1,-1,0));
            vertices->push_back(osg::Vec3(1,1,0));
            geometry->setVertexArray(vertices.get());
            osg::ref_ptr<osg::Vec4Array> colors = new osg::Vec4Array;
            colors->push_back(osg::Vec4(1,1,1,1));
            geometry->setColorArray(colors.get(),osg::Array::BIND_OVERALL);
            geometry->addPrimitiveSet(new osg::DrawArrays(GL_TRIANGLE_STRIP,0,4));
            geometry->setNodeMask(~PICK_MASK);
            geometry->getOrCreateStateSet()->addUniform(new osg::Uniform("sourceMarker",1));
            images[name] = geometry;
        }
    }

    osg::ref_ptr<osg::Node> CreateImageNode(const std::string& name,int width,int height,bool isRef) override
    {
        auto found = images.find(name);
        if(found != images.end())
        {
            return found->second.get();
        }
        return name.empty() ? osg::ref_ptr<osg::Node>() :
            CResourceLod::CreateImageNode(name,width,height,isRef);
    }

    osg::ref_ptr<osg::StateSet> GetOrCreateStateSet(unsigned mask) override
    {
        ++requests;
        auto state = CResourceLod::GetOrCreateStateSet(mask);
        if(state.valid())
        {
            state->setUserValue("nodeframe-state-mask",mask);
        }
        return state;
    }

    unsigned MaskOf(const osg::StateSet* state) const
    {
        if(state == nullptr)
        {
            return 0;
        }
        for(const auto& entry : m_mapType2StateSets)
        {
            if(entry.second.get() == state)
            {
                return entry.first;
            }
        }
        unsigned mask = 0;
        if(state->getUserValue("nodeframe-state-mask",mask))
        {
            return mask;
        }
        Check(false,"installed StateSet must belong to the real resource cache");
        return 0;
    }

    unsigned requests{0};
    std::map<std::string,osg::ref_ptr<osg::Geometry>> images;

};

// 调度边界保留单次回调、持续回调和下一帧执行的节点操作。
class Renderer final:public IRender
{
public:
    void AddUpdateOperation(osg::Operation* operation) override
    {
        operations.push_back(operation);
    }
    void ResetupThread() override {}
    void SubMessage(RenderCall* call) override { pending.Add(call); }
    void UpdateRender() override
    {
        std::vector<osg::ref_ptr<osg::Operation>> updates;
        updates.swap(operations);
        for(auto& operation : updates)
        {
            (*operation)(nullptr);
        }

        pending.Dispatch();
    }

    RenderQueue pending;

private:
    std::vector<osg::ref_ptr<osg::Operation>> operations;
};

class Scene final:public ISceneGraph
{
public:
    Scene():ISceneGraph(SCENEGRAPH_USER){}
    ~Scene() override = default;
    IWindow* GetMainWindow() override { return nullptr; }
    IWindow* CreateNewWindow() override { return nullptr; }
    bool DeleteWindow(IWindow*&) override { return false; }
    bool ContainWindow(IWindow*) const override { return false; }
    void SetQuickItem(QQuickItem*) override {}
    bool IsQuickItem(QQuickItem*) const override { return false; }
    IMap* GetMap() override { return nullptr; }
    ILoadResouce* ResouceLoader() const override { return &resources; }
    IRender* SceneGraphRender() override { return &renderer; }
    void Run() override { renderer.UpdateRender(); }

    mutable Resources resources;
    Renderer renderer;
};

// 测试子类仅使用原有接口和回调，可与修改前源码一起编译。
class SensorNode final:public CSceneSCone
{
public:
    explicit SensorNode(ISceneGraph* scene):CSceneSCone(scene){}
    osg::Geometry* Geometry() { return m_pGeometry.get(); }
    unsigned colorUpdates{0};
    unsigned shapeUpdates{0};
    unsigned colorInputStates{0};
    unsigned shapeInputStates{0};
    std::function<void()> afterColorUpdate;

protected:
    void UpdateColor() override
    {
        ++colorUpdates;
        colorInputStates = StateSet();
        ImplSceneShape<ISConeSensor>::UpdateColor();
        if(afterColorUpdate)
        {
            afterColorUpdate();
        }
    }
    void UpdateShape() override
    {
        ++shapeUpdates;
        shapeInputStates = StateSet();
        CSceneSCone::UpdateShape();
    }
};

osg::StateSet* SensorFaceState(SensorNode& sensor)
{
    auto transform = dynamic_cast<osg::MatrixTransform*>(sensor.GetOsgNode());
    if(transform == nullptr || transform->getNumChildren() < 2)
    {
        return nullptr;
    }
    return transform->getChild(1)->getStateSet();
}

class ImageNode final:public CSceneImage
{
public:
    explicit ImageNode(ISceneGraph* scene):CSceneImage(scene){}
    ~ImageNode() override = default;
};

class GeometryNode final:public ImplSceneGeometry<IPoint>
{
public:
    explicit GeometryNode(ISceneGraph* scene):ImplSceneGeometry<IPoint>(scene){}
    osg::Vec3Array* Vertices() { return m_pVertexArray.get(); }
    DealPoint* Converter() const
    {
        std::lock_guard<std::mutex> lock(m_propertyMutex);
        return m_pDealPoint;
    }

protected:
    void PointSizeChanged() override { ShapeChanged(); }
    void ImagePathChanged() override { ShapeChanged(); }
    void CreateShape() override
    {
        m_pDrawArrays = new osg::DrawArrays(GL_POINTS,0,0);
        m_pGeometry->addPrimitiveSet(m_pDrawArrays.get());
    }
    void UpdateShape() override { ImplSceneGeometry<IPoint>::UpdateShape(); }
};

class ReentrantPointConversion final:public DealPoint
{
public:
    explicit ReentrantPointConversion(GeometryNode& node):node(node){}
    bool Conversion(const std::vector<ScenePos>& source,std::vector<ScenePos>& output) override
    {
        if(!written)
        {
            written = true;
            node.SetMultPos({ScenePos{7,8,9},ScenePos{10,11,12}});
        }
        output = source;
        return true;
    }
    GeometryNode& node;
    bool written{false};
};

unsigned InstalledMask(ISceneNode& node)
{
    auto state = node.AsOsgSceneNode()->GetRealNode()->getStateSet();
    auto resources = static_cast<Resources*>(node.GetBoundSceneGraph()->ResouceLoader());
    return resources->MaskOf(state);
}

// 看门狗同时约束锁等待和 join；超时直接失败退出，避免悬挂线程继续访问栈。
class TestDeadline
{
public:
    explicit TestDeadline(const char* name):worker([this,name] {
        std::unique_lock<std::mutex> lock(mutex);
        if(!changed.wait_for(lock,std::chrono::seconds(5),[this] { return finished; }))
        {
            std::cerr << "FAIL: timeout: " << name << std::endl;
            std::_Exit(EXIT_FAILURE);
        }
    }){}
    ~TestDeadline()
    {
        {
            std::lock_guard<std::mutex> lock(mutex);
            finished = true;
        }
        changed.notify_all();
        worker.join();
    }

private:
    std::mutex mutex;
    std::condition_variable changed;
    bool finished{false};
    std::thread worker;
};

// 可控同步点，不依赖睡眠或线程调度顺序。
class CallbackGate
{
public:
    void EnterAndWait()
    {
        std::unique_lock<std::mutex> lock(mutex);
        entered = true;
        changed.notify_all();
        if(!changed.wait_for(lock,std::chrono::seconds(5),[this] { return released; }))
        {
            std::cerr << "FAIL: timeout waiting for callback release" << std::endl;
            std::_Exit(EXIT_FAILURE);
        }
    }
    void WaitForEntry()
    {
        std::unique_lock<std::mutex> lock(mutex);
        if(!changed.wait_for(lock,std::chrono::seconds(5),[this] { return entered; }))
        {
            std::cerr << "FAIL: timeout waiting for callback entry" << std::endl;
            std::_Exit(EXIT_FAILURE);
        }
    }
    void Release()
    {
        std::lock_guard<std::mutex> lock(mutex);
        released = true;
        changed.notify_all();
    }

private:
    std::mutex mutex;
    std::condition_variable changed;
    bool entered{false};
    bool released{false};
};

class QueueCall final:public RenderCall
{
public:
    void FrameCall() override
    {
        ++calls;
        if(action)
        {
            action();
        }
    }
    unsigned calls{0};
    std::function<void()> action;
};

class LodNode final:public ImplSceneLodGroup<ISceneLodGroup>
{
public:
    explicit LodNode(ISceneGraph* scene):ImplSceneLodGroup<ISceneLodGroup>(scene){}
    unsigned calls{0};

protected:
    void UpdateNodeFrame() override
    {
        ++calls;
        ImplSceneLodGroup<ISceneLodGroup>::UpdateNodeFrame();
    }
};

void TestRenderQueue()
{
    {
        CSafetyUniqueList<int> pending;
        pending.Add(1);
        pending.Add(1);
        pending.Add(2);
        std::list<int> batch;
        pending.TakeAll(batch);
        Check(batch == std::list<int>({1,2}),"TakeAll must preserve order and uniqueness");
        pending.Add(1);
        pending.TakeAll(batch);
        Check(batch == std::list<int>({1}),"TakeAll must also release the unique index");
    }

    {
        RenderQueue queue;
        QueueCall first;
        QueueCall second;
        std::vector<int> order;
        first.action = [&] { order.push_back(1); };
        second.action = [&] { order.push_back(2); };
        queue.Add(nullptr);
        queue.Add(&first);
        queue.Add(&second);
        queue.Add(&first);
        Check(queue.Dispatch() == 2 && order == std::vector<int>({1,2}),
            "queue must preserve subscription order and deduplicate");
        Check(queue.Empty() && queue.Dispatch() == 0,
            "single-frame callbacks must leave the queue");
    }

    {
        RenderQueue queue;
        QueueCall active;
        QueueCall shared;
        QueueCall first;
        QueueCall second;
        CallbackGate gate;
        active.action = [&] { gate.EnterAndWait(); };
        queue.Add(&active);
        std::size_t dispatched = 0;
        std::thread consumer([&] { dispatched = queue.Dispatch(); });
        gate.WaitForEntry();
        std::thread producerOne([&] {
            for(unsigned i = 0; i != 100; ++i)
            {
                queue.Add(&shared);
                queue.Add(&first);
            }
        });
        std::thread producerTwo([&] {
            for(unsigned i = 0; i != 100; ++i)
            {
                queue.Add(&shared);
                queue.Add(&second);
            }
        });
        producerOne.join();
        producerTwo.join();
        gate.Release();
        consumer.join();
        Check(dispatched == 1 && shared.calls == 0 && first.calls == 0 && second.calls == 0,
            "concurrent posts during dispatch must wait for the next frame");
        Check(queue.Dispatch() == 3 &&
            shared.calls == 1 && first.calls == 1 && second.calls == 1,
            "multiple producers must not lose or duplicate callbacks");
        Check(queue.Empty(),"concurrent one-shot posts must drain completely");
    }

    {
        RenderQueue queue;
        QueueCall call;
        std::size_t nested = 1;
        call.action = [&] {
            if(call.calls == 1)
            {
                queue.Add(&call);
                queue.Add(&call);
                nested = queue.Dispatch();
            }
        };
        queue.Add(&call);
        Check(queue.Dispatch() == 1 && call.calls == 1 && nested == 0,
            "reentrant subscription and dispatch must not execute in the current frame");
        Check(queue.Contains(&call) && queue.Dispatch() == 1 && call.calls == 2,
            "reentrant one-shot subscription must execute exactly once next frame");
        Check(queue.Empty(),"reentrant one-shot callback must finish");
    }

    {
        RenderQueue queue;
        QueueCall call;
        call.m_bCallOne = false;
        call.action = [&] {
            queue.Add(&call);
            if(call.calls == 3)
            {
                call.m_bCallOne = true;
            }
        };
        queue.Add(&call);
        Check(queue.Dispatch() == 1 && queue.Contains(&call),
            "continuous callback must remain scheduled");
        Check(queue.Dispatch() == 1 && call.calls == 2,
            "continuous and explicit subscriptions must share deduplication");
        // 第三次不再显式投递，恢复单次模式后应自然退出。
        call.action = [&] { call.m_bCallOne = true; };
        Check(queue.Dispatch() == 1 && call.calls == 3 && queue.Empty(),
            "continuous callback must stop when it restores one-shot mode");
    }

    {
        RenderQueue queue;
        QueueCall first;
        QueueCall second;
        bool retired = false;
        first.action = [&] { retired = second.Retire(); };
        queue.Add(&first);
        queue.Add(&second);
        Check(queue.Dispatch() == 1 && retired && second.calls == 0,
            "retiring a later callback must cancel it in the current batch");
        queue.Add(&second);
        Check(second.Retire() && queue.Dispatch() == 0 && queue.Empty(),
            "retirement must be permanent and repeatable");
    }

    {
        RenderQueue queue;
        QueueCall call;
        call.m_bCallOne = false;
        bool retiredDuringCall = true;
        call.action = [&] {
            retiredDuringCall = call.Retire();
            queue.Add(&call);
        };
        queue.Add(&call);
        Check(queue.Dispatch() == 1 && !retiredDuringCall,
            "self-retirement must return false without waiting");
        Check(call.Retire() && queue.Empty() && queue.Dispatch() == 0,
            "self-retirement must prevent continuous and explicit resubscription");
    }

    {
        RenderQueue queue;
        QueueCall call;
        CallbackGate gate;
        call.m_bCallOne = false;
        call.action = [&] { gate.EnterAndWait(); };
        queue.Add(&call);
        std::thread consumer([&] { queue.Dispatch(); });
        gate.WaitForEntry();
        const bool firstRetire = call.Retire();
        const bool secondRetire = call.Retire();
        queue.Add(&call);
        gate.Release();
        consumer.join();
        Check(!firstRetire && !secondRetire,
            "cross-thread retirement must report an executing callback without waiting");
        Check(call.calls == 1 && call.Retire() && queue.Empty() && queue.Dispatch() == 0,
            "cross-thread retirement must become reclaimable after callback completion");
    }

    {
        RenderQueue queue;
        QueueCall blocker;
        CallbackGate gate;
        blocker.action = [&] { gate.EnterAndWait(); };
        typename std::aligned_storage<sizeof(QueueCall),alignof(QueueCall)>::type storage;
        QueueCall* oldCall = new (&storage) QueueCall;
        queue.Add(&blocker);
        queue.Add(oldCall);
        std::size_t dispatched = 0;
        std::thread consumer([&] { dispatched = queue.Dispatch(); });
        gate.WaitForEntry();
        const bool retired = oldCall->Retire();
        // 旧登记已在当前批次；回收后同址新对象必须使用另一份登记。
        oldCall->~QueueCall();
        QueueCall* newCall = new (&storage) QueueCall;
        queue.Add(newCall);
        gate.Release();
        consumer.join();
        Check(retired && dispatched == 1 && newCall->calls == 0,
            "an old batch registration must not execute an object reconstructed at the same address");
        Check(queue.Dispatch() == 1 && newCall->calls == 1,
            "same-address replacement must execute only through its new subscription");
        Check(newCall->Retire(),"replacement must be reclaimable after dispatch");
        newCall->~QueueCall();
    }

    {
        RenderQueue queue;
        typename std::aligned_storage<sizeof(QueueCall),alignof(QueueCall)>::type storage;
        QueueCall* oldCall = new (&storage) QueueCall;
        queue.Add(oldCall);
        oldCall->~QueueCall();
        QueueCall* newCall = new (&storage) QueueCall;
        Check(queue.Dispatch() == 0 && newCall->calls == 0,
            "base destruction must invalidate a pending registration");
        queue.Add(newCall);
        Check(queue.Dispatch() == 1 && newCall->calls == 1,
            "base destruction must not retire a same-address replacement");
        newCall->Retire();
        newCall->~QueueCall();
    }

    {
        RenderQueue queue;
        QueueCall active;
        QueueCall later;
        QueueCall posted;
        CallbackGate gate;
        active.m_bCallOne = false;
        active.action = [&] { gate.EnterAndWait(); };
        queue.Add(&active);
        queue.Add(&later);
        std::size_t dispatched = 0;
        std::thread consumer([&] { dispatched = queue.Dispatch(); });
        gate.WaitForEntry();
        queue.Close();
        queue.Close();
        queue.Add(&posted);
        gate.Release();
        consumer.join();
        Check(dispatched == 1 && active.calls == 1 && later.calls == 0 && posted.calls == 0,
            "Close must finish the active callback and cancel callbacks that have not started");
        Check(queue.Empty() && queue.Dispatch() == 0,
            "Close must reject posts and continuous rescheduling permanently");
    }

    {
        RenderQueue queue;
        QueueCall first;
        QueueCall second;
        first.action = [&] { queue.Close(); };
        queue.Add(&first);
        queue.Add(&second);
        Check(queue.Dispatch() == 1 && second.calls == 0 && queue.Empty(),
            "Close from a callback must not deadlock or start later callbacks");
    }

    {
        RenderQueue first;
        RenderQueue second;
        QueueCall call;
        first.Add(&call);
        second.Add(&call);
        first.Close();
        Check(second.Dispatch() == 1 && call.calls == 1,
            "closing a queue must not retire callbacks owned by another queue");
        second.Add(&call);
        Check(call.Retire() && second.Dispatch() == 0,
            "retirement must invalidate the same registration in every queue");
    }
}

void TestSensorFrame()
{
    TestDeadline deadline("sensor concurrent property frame");
    Scene scene;
    SensorNode sensor(&scene);
    sensor.Init();
    const auto initialMask = InstalledMask(sensor);
    sensor.colorUpdates = sensor.shapeUpdates = 0;
    sensor.SetEffects(ISensor::UNIFORM_MOTION);
    sensor.SetColor(SceneColor(0.2f,0.4f,0.6f,0.5f));
    sensor.OpenLight(true);
    sensor.SetHAngle(30.0);
    sensor.SetHAngle(60.0);
    const auto before = scene.resources.requests;
    scene.renderer.UpdateRender();

    const unsigned enabled = PULSE_DRAW_STATE | BLEND_STATE | LIGHTING_STATE;
    Check(InstalledMask(sensor) == (initialMask | enabled),
        "sensor must install pulse, blend and lighting in the same frame");
    Check(scene.resources.requests == before + 1,"sensor must commit final state once");
    Check(scene.renderer.pending.Empty(),"sensor frame must not enqueue another state update");
    Check(sensor.colorUpdates == 1 && sensor.shapeUpdates == 1,
        "sensor color and geometry must each run once");
    Check((sensor.colorInputStates & PULSE_DRAW_STATE) != 0,
        "sensor effects must run before color");
    Check((sensor.shapeInputStates & (PULSE_DRAW_STATE | BLEND_STATE)) ==
        (PULSE_DRAW_STATE | BLEND_STATE),"color must run before geometry");
    auto colors = static_cast<osg::Vec4Array*>(sensor.Geometry()->getColorArray());
    Check(JUDGE_FLOAT_EQUAL(colors->at(0).a(),0.5f),"sensor geometry alpha");
    auto state = sensor.GetRealNode()->getStateSet();
    Check(state != nullptr &&
        (state->getMode(GL_BLEND) & osg::StateAttribute::ON) != 0,
        "real sensor state must enable GL_BLEND");
    Check(state != nullptr && state->getUniform("fPulseStep") != nullptr,
        "real sensor state must contain the pulse uniform");

    sensor.SetEffects(ISensor::NO_EFFECTE);
    sensor.SetColor(SceneColor(1,1,1,1));
    sensor.OpenLight(false);
    sensor.SetHAngle(90.0);
    const auto beforeOff = scene.resources.requests;
    scene.renderer.UpdateRender();
    Check(InstalledMask(sensor) == (initialMask & ~enabled),
        "sensor must remove pulse, blend and lighting while preserving other flags");
    Check(scene.resources.requests == beforeOff + 1,"sensor disable must commit once");
    Check(scene.renderer.pending.Empty(),"sensor disable must not enqueue another state update");
    Check(sensor.colorUpdates == 2 && sensor.shapeUpdates == 2,
        "sensor callbacks must not be duplicated");
    state = sensor.GetRealNode()->getStateSet();
    Check(state == nullptr ||
        (state->getMode(GL_BLEND) & osg::StateAttribute::ON) == 0,
        "real sensor state must stop enabling GL_BLEND");
    Check(state == nullptr || state->getUniform("fPulseStep") == nullptr,
        "real sensor state must remove the pulse uniform");

    const auto cleanRequests = scene.resources.requests;
    scene.renderer.SubMessage(&sensor);
    scene.renderer.UpdateRender();
    Check(scene.resources.requests == cleanRequests,"clean sensor frame must not commit");
    Check(sensor.colorUpdates == 2 && sensor.shapeUpdates == 2,
        "clean sensor frame must not update geometry or color");

    auto root = sensor.GetOsgNode();
    const auto normalMask = root->getNodeMask();
    Check(normalMask == ~PICK_MASK,"sensor outer node must own the non-pick mask");
    Check(sensor.Geometry()->getNodeMask() == ~0u,
        "sensor inner geometry must allow pick traversal");
    auto nodeState = root->getOrCreateStateSet();
    osg::ref_ptr<osg::Uniform> retained = new osg::Uniform("retainedUniform",1);
    nodeState->addUniform(retained.get());
    const auto& objectIDName = osgEarth::Registry::instance()->getObjectIndex()->
        getObjectIDUniformName();
    sensor.SetCanPick(true);
    scene.renderer.UpdateRender();
    Check(sensor.PickID() != 0 && root->getNodeMask() == PICK_MASK,
        "sensor pick enable");
    Check(root->getStateSet() == nodeState &&
        nodeState->getUniform("retainedUniform") == retained.get(),
        "sensor picking must preserve private StateSet and unrelated uniform references");
    Check(nodeState->getUniform(objectIDName) != nullptr,"sensor object ID uniform registration");
    sensor.SetCanPick(false);
    scene.renderer.UpdateRender();
    Check(sensor.PickID() == 0 && root->getNodeMask() == normalMask,
        "sensor pick disable must restore the outer mask");
    Check(root->getStateSet()->getUniform(objectIDName) == nullptr,
        "sensor pick disable must remove the object ID uniform");
    Check(sensor.Geometry()->getNodeMask() == ~0u &&
        root->getStateSet()->getUniform("retainedUniform") == retained.get(),
        "sensor pick disable must preserve inner traversal and unrelated uniforms");

    // Pause the real RenderQueue callback after it consumes this frame's color.
    // A concurrent setter must schedule the next frame without changing the active snapshot.
    sensor.SetColor(SceneColor(1,1,1,1));
    sensor.OpenLight(true);
    sensor.OpenCull(true);
    sensor.SetCanPick(false);
    scene.renderer.UpdateRender();
    const auto cullingBefore = sensor.GetRealNode()->getCullingActive();
    Check((InstalledMask(sensor) & LIGHTING_STATE) != 0 && cullingBefore,
        "concurrent property baseline must have lighting and culling enabled");
    CallbackGate consumed;
    sensor.afterColorUpdate = [&] { consumed.EnterAndWait(); };
    sensor.SetColor(SceneColor(0.1f,0.2f,0.3f,1.0f));
    std::thread frame([&] { scene.renderer.UpdateRender(); });
    consumed.WaitForEntry();
    sensor.SetColor(SceneColor(0.7f,0.6f,0.5f,0.4f));
    sensor.OpenLight(false);
    sensor.OpenCull(false);
    sensor.SetCanPick(true);
    Check(sensor.IsVisible() && sensor.GetRealNode()->getCullingActive() == cullingBefore &&
        (InstalledMask(sensor) & LIGHTING_STATE) != 0 && sensor.PickID() == 0,
        "setters during callback must preserve current OSG lighting, culling and picking");
    consumed.Release();
    frame.join();
    sensor.afterColorUpdate = {};
    colors = static_cast<osg::Vec4Array*>(sensor.Geometry()->getColorArray());
    Check(JUDGE_FLOAT_EQUAL(colors->at(0).a(),1.0f),
        "color written during callback must not alter the consumed frame snapshot");
    Check((InstalledMask(sensor) & BLEND_STATE) == 0,
        "first color snapshot must retain opaque blend state");
    Check(sensor.GetRealNode()->getCullingActive() == cullingBefore &&
        (InstalledMask(sensor) & LIGHTING_STATE) != 0 && sensor.PickID() == 0,
        "current frame must retain captured lighting, culling and picking values");
    Check(!scene.renderer.pending.Empty(),"concurrent color write must schedule another frame");
    scene.renderer.UpdateRender();
    colors = static_cast<osg::Vec4Array*>(sensor.Geometry()->getColorArray());
    Check(JUDGE_FLOAT_EQUAL(colors->at(0).a(),0.4f),
        "next frame must consume the latest concurrent color");
    Check((InstalledMask(sensor) & BLEND_STATE) != 0,
        "next frame must update blend state with the latest color");
    Check(!sensor.GetRealNode()->getCullingActive() &&
        (InstalledMask(sensor) & LIGHTING_STATE) == 0 && sensor.PickID() != 0,
        "next frame must apply light, culling and pick changes");
    Check(scene.renderer.pending.Empty(),"concurrent color update must converge without loss");
}

void TestGeometryFrame()
{
    TestDeadline deadline("geometry conversion reentrant update");
    Scene scene;
    GeometryNode first(&scene);
    GeometryNode second(&scene);
    first.Init();
    second.Init();
    ScenePos original;
    original.dX = 1;
    original.dY = 2;
    original.dZ = 3;
    ScenePos independent;
    independent.dX = 4;
    independent.dY = 5;
    independent.dZ = 6;
    first.AddPoint(original);
    second.AddPoint(independent);
    ReentrantPointConversion conversion(first);
    first.SetDealPoint(&conversion);

    scene.renderer.UpdateRender();
    Check(first.GetCount() == 2 && first.GetPoint(0).dX == 7 &&
        first.Vertices()->size() == 1 && first.Vertices()->at(0).x() == 1,
        "point written inside Conversion must not alter the in-flight old point snapshot");
    Check(first.GetPoint(-1) == ScenePos{} && first.GetPoint(2) == ScenePos{},
        "geometry point lookup must safely return zero outside its index range");
    Check(second.GetCount() == 1 && second.GetPoint(0) == independent &&
        second.Vertices()->size() == 1 && second.Vertices()->at(0).x() == 4,
        "point conversion writes must stay isolated from another geometry node");

    scene.renderer.UpdateRender();
    Check(first.Vertices()->size() == 2 && first.Vertices()->at(0).x() == 7 &&
        first.Vertices()->at(1).x() == 10,
        "next successful geometry submission must commit points written by Conversion");
}

void TestSensorProperties()
{
    TestDeadline deadline("sensor property snapshot isolation");
    Scene scene;
    SensorNode first(&scene);
    SensorNode second(&scene);
    first.Init();
    second.Init();
    first.SetEffects(ISensor::UNIFORM_MOTION);
    first.SetCount(4);
    first.SetFreq(2);
    first.SetOut(false);
    first.SetShowBack(false);
    second.SetEffects(ISensor::UNIFORM_MOTION);
    second.SetCount(5);
    second.SetFreq(4);
    second.SetOut(true);
    second.SetShowBack(true);
    scene.renderer.UpdateRender();

    auto pulseOne = first.GetRealNode()->getStateSet();
    auto pulseTwo = second.GetRealNode()->getStateSet();
    auto stepOne = pulseOne == nullptr ? nullptr : pulseOne->getUniform("fPulseStep");
    auto intervalOne = pulseOne == nullptr ? nullptr : pulseOne->getUniform("fPulseIntervalTime");
    auto outOne = pulseOne == nullptr ? nullptr : pulseOne->getUniform("bIsOut");
    auto stepTwo = pulseTwo == nullptr ? nullptr : pulseTwo->getUniform("fPulseStep");
    auto intervalTwo = pulseTwo == nullptr ? nullptr : pulseTwo->getUniform("fPulseIntervalTime");
    auto outTwo = pulseTwo == nullptr ? nullptr : pulseTwo->getUniform("bIsOut");
    float firstStep = 0.f;
    float firstInterval = 0.f;
    float secondStep = 0.f;
    float secondInterval = 0.f;
    bool firstOut = true;
    bool secondOut = false;
    Check(stepOne != nullptr && intervalOne != nullptr && outOne != nullptr &&
        stepOne->get(firstStep) && intervalOne->get(firstInterval) && outOne->get(firstOut) &&
        JUDGE_FLOAT_EQUAL(firstStep,0.25f) && JUDGE_FLOAT_EQUAL(firstInterval,0.5f) && !firstOut,
        "first sensor must install count, frequency and direction on its real state");
    Check(stepTwo != nullptr && intervalTwo != nullptr && outTwo != nullptr &&
        stepTwo->get(secondStep) && intervalTwo->get(secondInterval) && outTwo->get(secondOut) &&
        JUDGE_FLOAT_EQUAL(secondStep,0.2f) && JUDGE_FLOAT_EQUAL(secondInterval,0.25f) && secondOut,
        "second sensor must install independent count, frequency and direction values");
    auto faceOne = SensorFaceState(first);
    auto faceTwo = SensorFaceState(second);
    auto faceCullOne = faceOne == nullptr ? nullptr : dynamic_cast<const osg::CullFace*>(
        faceOne->getAttribute(osg::StateAttribute::CULLFACE));
    auto faceCullTwo = faceTwo == nullptr ? nullptr : dynamic_cast<const osg::CullFace*>(
        faceTwo->getAttribute(osg::StateAttribute::CULLFACE));
    auto facePrototype = scene.resources.GetOrCreateStateSet(FACE_STATE);
    Check(faceCullOne != nullptr && faceCullTwo == nullptr,
        "show-back request must enable culling only for the first sensor face branch");
    Check(facePrototype != nullptr && facePrototype->getAttribute(
            osg::StateAttribute::CULLFACE) == nullptr,
        "face culling changes must not pollute the shared FACE_STATE prototype");
    auto pulsePrototype = scene.resources.GetOrCreateStateSet(PULSE_DRAW_STATE);
    float prototypeStep = 0.f;
    float prototypeInterval = 0.f;
    bool prototypeOut = false;
    Check(pulsePrototype != nullptr && pulsePrototype->getUniform("fPulseStep") != nullptr &&
        pulsePrototype->getUniform("fPulseIntervalTime") != nullptr &&
        pulsePrototype->getUniform("bIsOut") != nullptr &&
        pulsePrototype->getUniform("fPulseStep")->get(prototypeStep) &&
        pulsePrototype->getUniform("fPulseIntervalTime")->get(prototypeInterval) &&
        pulsePrototype->getUniform("bIsOut")->get(prototypeOut) &&
        JUDGE_FLOAT_EQUAL(prototypeStep,0.1f) && JUDGE_FLOAT_EQUAL(prototypeInterval,1.f) &&
        prototypeOut,
        "sensor property updates must not write into the shared pulse prototype");
    Check(pulseOne != nullptr && pulseTwo != nullptr && pulseOne != pulseTwo &&
        stepOne != stepTwo && intervalOne != intervalTwo && outOne != outTwo,
        "sensor instances must hold independent private pulse state and uniforms");

    first.OpenLight(true);
    scene.renderer.UpdateRender();
    pulseOne = first.GetRealNode()->getStateSet();
    stepOne = pulseOne == nullptr ? nullptr : pulseOne->getUniform("fPulseStep");
    intervalOne = pulseOne == nullptr ? nullptr : pulseOne->getUniform("fPulseIntervalTime");
    Check(pulseOne != nullptr && stepOne != nullptr && intervalOne != nullptr &&
        stepOne->get(firstStep) && intervalOne->get(firstInterval) &&
        JUDGE_FLOAT_EQUAL(firstStep,0.25f) && JUDGE_FLOAT_EQUAL(firstInterval,0.5f) &&
        (InstalledMask(first) & (PULSE_DRAW_STATE | LIGHTING_STATE)) ==
            (PULSE_DRAW_STATE | LIGHTING_STATE),
        "rebuilding common state for lighting must preserve sensor pulse uniforms");

    first.SetCount(0);
    first.SetFreq(0);
    Check(first.Count() == 4 && first.Freq() == 2,
        "zero sensor count and frequency must preserve the prior requested values");
    first.SetColor(SceneColor(0.3f,0.4f,0.5f,1.f));
    CallbackGate consumed;
    first.afterColorUpdate = [&] { consumed.EnterAndWait(); };
    std::thread frame([&] { scene.renderer.UpdateRender(); });
    consumed.WaitForEntry();
    first.SetCount(8);
    first.SetFreq(4);
    first.SetOut(true);
    Check(first.Count() == 8 && first.Freq() == 4 && first.IsOut(),
        "sensor setters must expose new requests immediately during a frame");
    consumed.Release();
    frame.join();
    first.afterColorUpdate = {};
    pulseOne = first.GetRealNode()->getStateSet();
    stepOne = pulseOne == nullptr ? nullptr : pulseOne->getUniform("fPulseStep");
    intervalOne = pulseOne == nullptr ? nullptr : pulseOne->getUniform("fPulseIntervalTime");
    outOne = pulseOne == nullptr ? nullptr : pulseOne->getUniform("bIsOut");
    firstStep = firstInterval = 0.f;
    firstOut = true;
    Check(stepOne != nullptr && intervalOne != nullptr && outOne != nullptr &&
        stepOne->get(firstStep) && intervalOne->get(firstInterval) && outOne->get(firstOut) &&
        JUDGE_FLOAT_EQUAL(firstStep,0.25f) && JUDGE_FLOAT_EQUAL(firstInterval,0.5f) && !firstOut,
        "in-frame sensor writes must leave the consumed pulse snapshot unchanged");
    scene.renderer.UpdateRender();
    pulseOne = first.GetRealNode()->getStateSet();
    stepOne = pulseOne == nullptr ? nullptr : pulseOne->getUniform("fPulseStep");
    intervalOne = pulseOne == nullptr ? nullptr : pulseOne->getUniform("fPulseIntervalTime");
    outOne = pulseOne == nullptr ? nullptr : pulseOne->getUniform("bIsOut");
    firstStep = firstInterval = 0.f;
    firstOut = false;
    Check(stepOne != nullptr && intervalOne != nullptr && outOne != nullptr &&
        stepOne->get(firstStep) && intervalOne->get(firstInterval) && outOne->get(firstOut) &&
        JUDGE_FLOAT_EQUAL(firstStep,0.125f) && JUDGE_FLOAT_EQUAL(firstInterval,0.25f) && firstOut,
        "next sensor frame must consume the latest count, frequency and direction");

    first.SetEffects(ISensor::NO_EFFECTE);
    scene.renderer.UpdateRender();
    pulseOne = first.GetRealNode()->getStateSet();
    pulseTwo = second.GetRealNode()->getStateSet();
    Check((InstalledMask(first) & PULSE_DRAW_STATE) == 0 &&
        (InstalledMask(second) & PULSE_DRAW_STATE) != 0 &&
        (pulseOne == nullptr || pulseOne->getUniform("fPulseStep") == nullptr) &&
        pulseTwo != nullptr && pulseTwo->getUniform("fPulseStep") != nullptr,
        "disabling one sensor pulse must clear its private uniforms only");
}

void TestCommonAbilities()
{
    Scene scene;
    CSceneLabel label(&scene);
    CSceneLabel other(&scene);
    label.Init();
    other.Init();
    ICommonSceneNode& common = label;
    ICommonSceneNode& otherCommon = other;
    common.MergeStateSet(DEPTH_TEST_OFF | FLASH_DRAW_STATE);
    otherCommon.MergeStateSet(DEPTH_TEST_OFF);
    auto combined = common.GetOrCreateAbility(
        static_cast<ABILITY_TYPE>(FLASH_ABILITY | FLAT_ABILITY));
    auto flash = common.GetOrCreateAbility(FLASH_ABILITY);
    auto flat = common.GetOrCreateAbility(FLAT_ABILITY);
    Check(combined != nullptr && combined->AsFlashAbility() != nullptr &&
        combined == flash && flat != nullptr && flat->AsFlatAbility() != nullptr &&
        flat != flash,
        "combined ability creation must create and reuse flash plus flat abilities");
    Check(common.GetOrCreateAbility(AUTOSCAL_ABILITY) == nullptr,
        "unsupported ability requests must not create an ability");
    if(flash == nullptr || flat == nullptr || flash->AsFlashAbility() == nullptr ||
       flat->AsFlatAbility() == nullptr)
    {
        return;
    }

    auto flashAbility = flash->AsFlashAbility();
    auto flatAbility = flat->AsFlatAbility();
    auto otherFlashNode = otherCommon.GetOrCreateAbility(FLASH_ABILITY);
    auto otherFlatNode = otherCommon.GetOrCreateAbility(FLAT_ABILITY);
    auto otherFlash = otherFlashNode == nullptr ? nullptr : otherFlashNode->AsFlashAbility();
    Check(otherFlash != nullptr && otherFlatNode != nullptr &&
        otherFlatNode->AsFlatAbility() != nullptr,
        "second node must receive its own real flash and flat abilities");
    if(otherFlash == nullptr || otherFlatNode == nullptr)
    {
        return;
    }
    flashAbility->SetFlashFreq(4);
    flashAbility->SetFlashColor(SceneColor(0.2f,0.4f,0.6f,1.f));
    flashAbility->SetFlash(true);
    otherFlash->SetFlashFreq(2);
    otherFlash->SetFlashColor(SceneColor(0.8f,0.3f,0.1f,1.f));
    otherFlash->SetFlash(true);
    scene.renderer.UpdateRender();
    auto state = label.GetRealNode()->getStateSet();
    float flashInterval = 0.f;
    Check(state != nullptr && state->getUniform("flashIntervalTime") != nullptr &&
        state->getUniform("flashIntervalTime")->get(flashInterval) &&
        JUDGE_FLOAT_EQUAL(flashInterval,0.25f) &&
        (InstalledMask(label) & FLASH_DRAW_STATE) != 0,
        "real flash state must install its interval uniform and state bit");
    auto otherState = other.GetRealNode()->getStateSet();
    auto flashPrototype = scene.resources.GetOrCreateStateSet(InstalledMask(label));
    float prototypeInterval = 0.f;
    osg::Vec4 prototypeFlashColor;
    float otherFlashInterval = 0.f;
    osg::Vec4 otherFlashColor;
    Check(state != nullptr && otherState != nullptr && flashPrototype != nullptr &&
        InstalledMask(label) == InstalledMask(other) &&
        state != flashPrototype.get() && otherState != flashPrototype.get() && state != otherState &&
        otherState->getUniform("flashIntervalTime") != nullptr &&
        otherState->getUniform("flashIntervalTime")->get(otherFlashInterval) &&
        JUDGE_FLOAT_EQUAL(otherFlashInterval,0.5f) &&
        otherState->getUniform("flashIntervalTime") != state->getUniform("flashIntervalTime") &&
        otherState->getUniform("flashColor") != nullptr &&
        otherState->getUniform("flashColor")->get(otherFlashColor) &&
        JUDGE_FLOAT_EQUAL(otherFlashColor.r(),0.8f) &&
        flashPrototype->getUniform("flashIntervalTime") != nullptr &&
        flashPrototype->getUniform("flashIntervalTime")->get(prototypeInterval) &&
        JUDGE_FLOAT_EQUAL(prototypeInterval,1.f) &&
        flashPrototype->getUniform("flashColor") != nullptr &&
        flashPrototype->getUniform("flashColor")->get(prototypeFlashColor) &&
        JUDGE_FLOAT_EQUAL(prototypeFlashColor.r(),1.f) &&
        JUDGE_FLOAT_EQUAL(prototypeFlashColor.g(),0.f) &&
        JUDGE_FLOAT_EQUAL(prototypeFlashColor.b(),0.f) &&
        flashPrototype->getUniform("flashIntervalTime") !=
            state->getUniform("flashIntervalTime") &&
        flashPrototype->getUniform("flashIntervalTime") !=
            otherState->getUniform("flashIntervalTime") &&
        flashPrototype->getUniform("flashColor") != state->getUniform("flashColor") &&
        flashPrototype->getUniform("flashColor") != otherState->getUniform("flashColor"),
        "two flash abilities on one resource prototype must keep independent frequencies");
    osg::Vec4 flashColor;
    Check(state != nullptr && state->getUniform("flashColor") != nullptr &&
        state->getUniform("flashColor")->get(flashColor) &&
        JUDGE_FLOAT_EQUAL(flashColor.r(),0.2f) &&
        JUDGE_FLOAT_EQUAL(flashColor.g(),0.4f) &&
        JUDGE_FLOAT_EQUAL(flashColor.b(),0.6f),
        "flash ability color must reach its real private uniform");

    flashAbility->SetFlashFreq(120);
    scene.renderer.UpdateRender();
    state = label.GetRealNode()->getStateSet();
    otherState = other.GetRealNode()->getStateSet();
    flashInterval = otherFlashInterval = 0.f;
    Check(flashAbility->GetFlashFreq() == 60 && state != nullptr &&
        state->getUniform("flashIntervalTime") != nullptr &&
        state->getUniform("flashIntervalTime")->get(flashInterval) &&
        JUDGE_FLOAT_EQUAL(flashInterval,1.f/60.f) && otherState != nullptr &&
        otherState->getUniform("flashIntervalTime") != nullptr &&
        otherState->getUniform("flashIntervalTime")->get(otherFlashInterval) &&
        JUDGE_FLOAT_EQUAL(otherFlashInterval,0.5f),
        "flash frequency must clamp at 60 Hz without changing the other node");
    flashAbility->SetFlashFreq(0);
    scene.renderer.UpdateRender();
    state = label.GetRealNode()->getStateSet();
    otherState = other.GetRealNode()->getStateSet();
    flashInterval = otherFlashInterval = 0.f;
    Check(flashAbility->GetFlashFreq() == 0 && state != nullptr &&
        state->getUniform("flashIntervalTime") != nullptr &&
        state->getUniform("flashIntervalTime")->get(flashInterval) &&
        flashInterval == -1.f && otherState != nullptr &&
        otherState->getUniform("flashIntervalTime") != nullptr &&
        otherState->getUniform("flashIntervalTime")->get(otherFlashInterval) &&
        JUDGE_FLOAT_EQUAL(otherFlashInterval,0.5f),
        "nonpositive flash frequency must keep a fixed-color negative interval only on its node");

    FlatArea hole;
    std::set<int> indices;
    for(unsigned i = 0; i != 10; ++i)
    {
        indices.insert(flatAbility->AddHole(hole));
    }
    Check(indices.size() == 10 && *indices.begin() == 0 && *indices.rbegin() == 9 &&
        flatAbility->AddHole(hole) == -1,
        "flat ability must accept ten valid holes and reject the next one");
    scene.renderer.UpdateRender();
    state = label.GetRealNode()->getStateSet();
    int holeCount = 0;
    Check(state != nullptr && state->getUniform("polySize") != nullptr &&
        state->getUniform("polySize")->get(holeCount) && holeCount == 10 &&
        (InstalledMask(label) & FLAT_STATE) != 0,
        "real flat state must expose all committed holes");
    Check(flatAbility->RemoveHole(4) && !flatAbility->RemoveHole(4) &&
        flatAbility->AddHole(hole) == 4,
        "flat ability must remove only valid holes and reuse a freed index");
    scene.renderer.UpdateRender();
    state = label.GetRealNode()->getStateSet();
    holeCount = 0;
    Check(state != nullptr && state->getUniform("polySize") != nullptr &&
        state->getUniform("polySize")->get(holeCount) && holeCount == 10,
        "flat uniform must reflect index reuse after a hole removal");

    Check(common.RemoveAbility(FLAT_ABILITY) && !common.RemoveAbility(FLAT_ABILITY),
        "flat ability removal must report one real removal only");
    auto replacementFlat = common.GetOrCreateAbility(FLAT_ABILITY);
    Check(replacementFlat != nullptr && replacementFlat->AsFlatAbility() != nullptr,
        "same-frame flat ability removal and recreation must return a usable flat ability");
    scene.renderer.UpdateRender();
    state = label.GetRealNode()->getStateSet();
    holeCount = -1;
    Check(state != nullptr && state->getUniform("polySize") != nullptr &&
        state->getUniform("polySize")->get(holeCount) && holeCount == 0 &&
        (InstalledMask(label) & FLAT_STATE) != 0,
        "recreated flat ability must reset stale private hole data");

    flashAbility->SetFlash(false);
    scene.renderer.UpdateRender();
    state = label.GetRealNode()->getStateSet();
    Check(flashPrototype != nullptr && (InstalledMask(label) & FLASH_DRAW_STATE) != 0 &&
        state != nullptr &&
        state->getUniform("flashIntervalTime") == flashPrototype->getUniform("flashIntervalTime") &&
        state->getUniform("flashColor") == flashPrototype->getUniform("flashColor"),
        "stopping flash must retain the same-named manual state without private ability data");
    Check(common.RemoveAbility(static_cast<ABILITY_TYPE>(FLASH_ABILITY | FLAT_ABILITY)) &&
        !common.RemoveAbility(static_cast<ABILITY_TYPE>(FLASH_ABILITY | FLAT_ABILITY)),
        "combined ability removal must report one real removal only");
    scene.renderer.UpdateRender();
    state = label.GetRealNode()->getStateSet();
    auto manualFlashPrototype = scene.resources.GetOrCreateStateSet(InstalledMask(label));
    Check(manualFlashPrototype != nullptr && state != nullptr &&
        (InstalledMask(label) & FLAT_STATE) == 0 &&
        (InstalledMask(label) & FLASH_DRAW_STATE) != 0 &&
        state->getUniform("flashIntervalTime") ==
            manualFlashPrototype->getUniform("flashIntervalTime") &&
        state->getUniform("flashColor") == manualFlashPrototype->getUniform("flashColor") &&
        state->getUniform("polySize") == nullptr && state->getUniform("inVertex") == nullptr &&
        (InstalledMask(label) & DEPTH_TEST_OFF) != 0 &&
        (InstalledMask(other) & (FLASH_DRAW_STATE | FLAT_STATE)) ==
            (FLASH_DRAW_STATE | FLAT_STATE),
        "combined removal must clear private abilities, preserve manual state and other node");
    Check(flashPrototype->getUniform("flashIntervalTime") != nullptr &&
        flashPrototype->getUniform("flashIntervalTime")->get(prototypeInterval) &&
        JUDGE_FLOAT_EQUAL(prototypeInterval,1.f) &&
        flashPrototype->getUniform("flashColor") != nullptr &&
        flashPrototype->getUniform("flashColor")->get(prototypeFlashColor) &&
        JUDGE_FLOAT_EQUAL(prototypeFlashColor.r(),1.f) &&
        JUDGE_FLOAT_EQUAL(prototypeFlashColor.g(),0.f) &&
        JUDGE_FLOAT_EQUAL(prototypeFlashColor.b(),0.f),
        "removing node abilities must leave the cached flash prototype unchanged");
    common.RemoveStateSet(FLASH_DRAW_STATE);
    scene.renderer.UpdateRender();
    state = label.GetRealNode()->getStateSet();
    Check((InstalledMask(label) & FLASH_DRAW_STATE) == 0 && state != nullptr &&
        state->getUniform("flashIntervalTime") == nullptr &&
        state->getUniform("flashColor") == nullptr,
        "removing the independent manual flash state must finally clear its bit and uniforms");
}

void TestAtmosphereAndDepth()
{
    Scene scene;
    SensorNode sensor(&scene);
    sensor.Init();
    const auto initialMask = InstalledMask(sensor);
    sensor.colorUpdates = sensor.shapeUpdates = 0;
    ICommonSceneNode& common = sensor;
    common.MergeStateSet(ATMOSPHERE_DRAW_STATE | DONT_WRIT_DEPTH);
    common.AlwasOnTop(true);
    Check(common.IsAlwasOnTop() && (common.StateSet() & DEPTH_TEST_OFF) != 0 &&
        (InstalledMask(sensor) & DEPTH_TEST_OFF) == 0,
        "always-on-top request must be immediate while its OSG state waits for the frame");
    sensor.SetColor(SceneColor(1,1,1,0.5f));
    sensor.SetHAngle(30.0);
    sensor.SetHAngle(60.0);
    const auto before = scene.resources.requests;
    scene.renderer.UpdateRender();
    const unsigned enabled = ATMOSPHERE_DRAW_STATE | DONT_WRIT_DEPTH | DEPTH_TEST_OFF;
    Check(InstalledMask(sensor) == (initialMask | enabled | BLEND_STATE),
        "shape frame must combine atmosphere, depth and transparency");
    Check(scene.resources.requests == before + 1,"shape must commit merged states once");
    Check(sensor.colorUpdates == 1 && sensor.shapeUpdates == 1,
        "atmosphere state must pass through color and geometry updates");
    Check(scene.renderer.pending.Empty(),"atmosphere shape frame must not enqueue another update");
    auto state = sensor.GetRealNode()->getStateSet();
    auto depth = state == nullptr ? nullptr :
        dynamic_cast<const osg::Depth*>(state->getAttribute(osg::StateAttribute::DEPTH));
    Check(depth != nullptr && !depth->getWriteMask(),
        "real atmosphere state must disable depth writes");
    Check(state != nullptr && state->getUniform("oe_sky_exposure") != nullptr,
        "real atmosphere state must contain the sky exposure uniform");
    Check(state != nullptr &&
        (state->getMode(GL_DEPTH_TEST) &
            (osg::StateAttribute::ON | osg::StateAttribute::INHERIT)) == 0,
        "real atmosphere state must explicitly disable GL_DEPTH_TEST");

    common.RemoveStateSet(ATMOSPHERE_DRAW_STATE | DONT_WRIT_DEPTH);
    common.AlwasOnTop(false);
    Check(!common.IsAlwasOnTop() && (common.StateSet() & DEPTH_TEST_OFF) == 0 &&
        (InstalledMask(sensor) & DEPTH_TEST_OFF) != 0,
        "always-on-top disable must be immediate while OSG retains the prior frame state");
    sensor.SetColor(SceneColor(1,1,1,0.25f));
    sensor.SetHAngle(90.0);
    const auto beforeOff = scene.resources.requests;
    scene.renderer.UpdateRender();
    Check(InstalledMask(sensor) == ((initialMask & ~enabled) | BLEND_STATE),
        "atmosphere and depth removal must preserve transparency and other flags");
    Check(scene.resources.requests == beforeOff + 1,"atmosphere disable must commit once");
    Check(sensor.colorUpdates == 2 && sensor.shapeUpdates == 2,
        "atmosphere disable must retain the shape update chain");
    Check(scene.renderer.pending.Empty(),"atmosphere disable must not enqueue another update");
    state = sensor.GetRealNode()->getStateSet();
    depth = state == nullptr ? nullptr :
        dynamic_cast<const osg::Depth*>(state->getAttribute(osg::StateAttribute::DEPTH));
    Check(depth == nullptr || depth->getWriteMask(),
        "removing atmosphere depth flags must restore default depth writes");
    Check(state == nullptr || state->getUniform("oe_sky_exposure") == nullptr,
        "removing atmosphere must remove the sky exposure uniform");
    Check(state == nullptr ||
        (state->getMode(GL_DEPTH_TEST) &
            (osg::StateAttribute::ON | osg::StateAttribute::INHERIT)) != 0,
        "removing depth override must allow inherited or enabled GL_DEPTH_TEST");
}

void TestFlashSingleFrame()
{
    Scene scene;
    ImplSceneFlashGroup<ISceneFlashGroup> flash(&scene);
    const auto beforeInit = scene.resources.requests;
    flash.Init();
    Check(scene.resources.requests == beforeInit + 1,"flash initialization must apply state once");
    auto prototype=scene.resources.GetOrCreateStateSet(FLASH_DRAW_STATE);
    float prototypeInterval=0;
    Check(prototype->getUniform("flashIntervalTime")->get(prototypeInterval) &&
        JUDGE_FLOAT_EQUAL(prototypeInterval,1.f),"real flash prototype interval");
    ImplSceneFlashGroup<ISceneFlashGroup> other(&scene);
    other.Init();
    flash.SetFlashColor(SceneColor(.2f,.4f,.6f,1.f));
    flash.SetFlashFreq(4.f);
    flash.SetFlash(false);
    flash.OpenLight(true);
    const auto before = scene.resources.requests;
    scene.renderer.UpdateRender();
    Check(scene.resources.requests == before + 1,"flash common state must commit once");
    Check((InstalledMask(flash) & (FLASH_DRAW_STATE | LIGHTING_STATE)) ==
        LIGHTING_STATE,"disabled group must remove its flash shader and retain lighting");
    Check((static_cast<ISceneFlashGroup&>(flash).StateSet() & FLASH_DRAW_STATE) == 0 &&
        (InstalledMask(other) & FLASH_DRAW_STATE) != 0,
        "group query and other instance must reflect independent flash states");
    Check(flash.GetRealNode()->getStateSet()->getUniform("flashColor") == nullptr,
        "disabled group must not leave flash uniforms on its program state");
    Check(scene.renderer.pending.Empty(),"single-frame group must leave the render queue");

    const auto cleanRequests = scene.resources.requests;
    scene.renderer.SubMessage(&flash);
    scene.renderer.UpdateRender();
    Check(scene.resources.requests == cleanRequests,"clean flash frame must not commit");

    flash.SetFlash(true);
    const auto beforeOn=scene.resources.requests;
    scene.renderer.UpdateRender();
    auto state=flash.GetRealNode()->getStateSet();
    float interval=0;
    osg::Vec4 color;
    Check(scene.resources.requests == beforeOn+1 &&
        (InstalledMask(flash) & (FLASH_DRAW_STATE | LIGHTING_STATE)) ==
            (FLASH_DRAW_STATE | LIGHTING_STATE),"reopened flash and lighting must commit once");
    Check(state->getUniform("flashIntervalTime")->get(interval) &&
        JUDGE_FLOAT_EQUAL(interval,.25f) && state->getUniform("flashColor")->get(color) &&
        color == osg::Vec4(.2f,.4f,.6f,1.f),"reopen must retain group color and frequency");
    Check(state != prototype.get() && state != other.GetRealNode()->getStateSet() &&
        state->getUniform("flashColor") != prototype->getUniform("flashColor"),
        "group uniforms must be owned by the instance");
    Check(prototype->getUniform("flashIntervalTime")->get(interval) &&
        JUDGE_FLOAT_EQUAL(interval,prototypeInterval),"group changes must preserve cached prototype");

    ICommonSceneNode& common=flash;
    common.MergeStateSet(FLASH_DRAW_STATE | DEPTH_TEST_OFF);
    flash.SetFlash(false);
    scene.renderer.UpdateRender();
    Check((InstalledMask(flash) & (FLASH_DRAW_STATE | DEPTH_TEST_OFF | LIGHTING_STATE)) ==
        (FLASH_DRAW_STATE | DEPTH_TEST_OFF | LIGHTING_STATE),
        "group disable must preserve independently requested manual states");
    common.RemoveStateSet(FLASH_DRAW_STATE);
    auto ability=common.GetOrCreateAbility(FLASH_ABILITY)->AsFlashAbility();
    ability->SetFlashColor(SceneColor(.7f,.8f,.9f,1.f));
    scene.renderer.UpdateRender();
    Check((InstalledMask(flash) & FLASH_DRAW_STATE) != 0 &&
        flash.GetRealNode()->getStateSet()->getUniform("flashColor")->get(color) &&
        color == osg::Vec4(.7f,.8f,.9f,1.f),
        "disabled group must preserve its independent node ability");
    common.RemoveAbility(FLASH_ABILITY);
    scene.renderer.UpdateRender();
    Check((InstalledMask(flash) & FLASH_DRAW_STATE) == 0,
        "last independent flash source removal must remove the shader");
}

void TestLodRetry()
{
    Scene scene;
    LodNode lod(&scene);
    ImplSceneGroup<ISceneGroup> first(&scene);
    ImplSceneGroup<ISceneGroup> second(&scene);
    lod.Init();
    first.Init();
    second.Init();
    lod.SetLevelsInfo(std::vector<float>{10.0f});
    lod.OpenLight(true);
    scene.renderer.UpdateRender();
    RenderCall* call = &lod;
    Check(!call->m_bCallOne && scene.renderer.pending.Contains(call),
        "LOD must remain scheduled while children are missing");
    Check((InstalledMask(lod) & LIGHTING_STATE) != 0,
        "LOD waiting must not skip common state");

    // Keep a clean waiting frame separate from the two child light commits on insertion.
    const auto beforeCleanWait = scene.resources.requests;
    scene.renderer.UpdateRender();
    Check(scene.resources.requests == beforeCleanWait,
        "clean LOD waiting frame must not recommit state");
    Check(!call->m_bCallOne && scene.renderer.pending.Contains(call) && lod.calls == 2,
        "clean LOD waiting frame must remain scheduled exactly once");

    Check(lod.AddSceneNode(&first) && lod.AddSceneNode(&second),"LOD child insertion");
    Check((InstalledMask(first) & LIGHTING_STATE) == 0 &&
        (InstalledMask(second) & LIGHTING_STATE) == 0,
        "new LOD children must remain unlit before their insertion frame");
    const auto beforeRetry = scene.resources.requests;
    scene.renderer.UpdateRender();
    auto osgLod = dynamic_cast<osg::LOD*>(lod.GetOsgNode());
    if(Check(osgLod != nullptr && osgLod->getNumChildren() == 2,"real OSG LOD children"))
    {
        Check(osgLod->getMinRange(0) == 10.0f && osgLod->getMaxRange(0) == FLT_MAX,
            "LOD far range after retry");
        Check(osgLod->getMinRange(1) == 0.0f && osgLod->getMaxRange(1) == 10.0f,
            "LOD near range after retry");
    }
    Check(call->m_bCallOne && !scene.renderer.pending.Contains(call),
        "LOD must recover single-frame scheduling after retry");
    Check(lod.calls == 3,"LOD must execute once per scheduled frame including clean waiting");
    Check((InstalledMask(first) & LIGHTING_STATE) != 0 &&
        (InstalledMask(second) & LIGHTING_STATE) != 0,
        "LOD retry must commit light state to both newly inserted children");
    Check(scene.resources.requests == beforeRetry + 2,
        "LOD retry must commit only the two newly lit child states");

    lod.SetNodeChangeType(ISceneLodGroup::NODE_SCREEN_PIXEL);
    scene.renderer.UpdateRender();
    Check(osgLod != nullptr && osgLod->getRangeMode() == osg::LOD::PIXEL_SIZE_ON_SCREEN,
        "LOD mode update after retry");
}

void TestImages()
{
    Scene scene;
    ImageNode first(&scene);
    ImageNode second(&scene);
    first.Init();
    second.Init();
    first.SetImagePath("one");
    second.SetImagePath("one");
    scene.renderer.UpdateRender();
    if(!Check(first.GetOsgNode() != nullptr && second.GetOsgNode() != nullptr,"image geometry creation"))
    {
        return;
    }
    Check(first.GetOsgNode() != second.GetOsgNode(),"shared image must have separate instance nodes");
    const auto normalMask = second.GetOsgNode()->getNodeMask();
    first.SetCanPick(true);
    second.SetCanPick(true);
    first.OpenLight(true);
    static_cast<ICommonSceneNode&>(first).AlwasOnTop(true);
    scene.renderer.UpdateRender();
    const auto secondID = second.PickID();
    const auto& objectIDName = osgEarth::Registry::instance()->getObjectIndex()->
        getObjectIDUniformName();
    Check(first.PickID() != 0 && secondID != 0 && first.PickID() != secondID,
        "shared images must have distinct pick IDs");
    Check(first.GetOsgNode()->getNodeMask() == PICK_MASK &&
        second.GetOsgNode()->getNodeMask() == PICK_MASK,"image pick masks");
    Check(first.GetOsgNode()->getStateSet() != second.GetOsgNode()->getStateSet(),
        "image pick uniforms must use separate StateSets");
    Check(scene.resources.images["one"]->getStateSet()->getUniformList().size() == 1,
        "tagging an image must not write into its shared source StateSet");
    Check((InstalledMask(first) & (GLOBAL_DRAW_STATE | BLEND_STATE | LIGHTING_STATE | DEPTH_TEST_OFF)) ==
        (GLOBAL_DRAW_STATE | BLEND_STATE | LIGHTING_STATE | DEPTH_TEST_OFF),
        "image must run common state processing");
    Check((InstalledMask(second) & (LIGHTING_STATE | DEPTH_TEST_OFF)) == 0,
        "shared image common states must remain independent");

    first.SetVisible(false);
    Check(!first.IsVisible() && first.GetOsgNode()->getNodeMask() == PICK_MASK,
        "image visibility setter must defer OSG mask mutation until the frame");
    scene.renderer.UpdateRender();
    Check(first.GetOsgNode()->getNodeMask() == 0 &&
        second.GetOsgNode()->getNodeMask() == PICK_MASK,"image visibility isolation");
    first.SetCanPick(false);
    scene.renderer.UpdateRender();
    Check(first.PickID() == 0 && first.GetOsgNode()->getNodeMask() == 0,
        "disabling pick must keep a hidden image hidden");
    Check(first.GetOsgNode()->getStateSet()->getUniform(objectIDName) == nullptr,
        "image pick disable must remove the object ID uniform");
    first.SetCanPick(true);
    scene.renderer.UpdateRender();
    Check(first.PickID() != 0 && first.GetOsgNode()->getNodeMask() == 0,
        "enabling pick must keep a hidden image hidden");

    osg::ref_ptr<osg::Node> oldRoot = first.GetOsgNode();
    const auto oldID = first.PickID();
    Check(oldRoot->getStateSet()->getUniform(objectIDName) != nullptr,
        "original image must be tagged before replacement");
    first.SetImagePath("two");
    scene.renderer.UpdateRender();
    Check(first.GetOsgNode() != oldRoot.get() && first.GetOsgNode()->getNodeMask() == 0,
        "replacement image must preserve hidden state");
    Check(first.PickID() != 0 && first.PickID() != oldID && second.PickID() == secondID,
        "replacement image must retain picking without changing another instance");
    Check(oldRoot->getStateSet()->getUniform(objectIDName) == nullptr,
        "replacement must remove the original image object ID uniform");
    Check(first.GetOsgNode()->getStateSet()->getUniform(objectIDName) != nullptr,
        "replacement image must receive its own object ID uniform");
    Check(scene.resources.images["two"]->getStateSet()->getUniformList().size() == 1,
        "replacement image source StateSet must remain untagged");
    first.SetVisible(true);
    Check(first.IsVisible() && first.GetOsgNode()->getNodeMask() == 0,
        "showing an image must defer OSG mask restoration until the frame");
    scene.renderer.UpdateRender();
    Check(first.GetOsgNode()->getNodeMask() == PICK_MASK,"showing a pickable image must restore pick mask");
    first.SetCanPick(false);
    scene.renderer.UpdateRender();
    Check(first.GetOsgNode()->getNodeMask() == normalMask,"image normal mask restoration");
    Check(first.PickID() == 0 &&
        first.GetOsgNode()->getStateSet()->getUniform(objectIDName) == nullptr,
        "replacement image pick disable must clear its ID and uniform");
    Check(second.GetOsgNode()->getNodeMask() == PICK_MASK && second.PickID() == secondID,
        "image mask restoration must not affect another instance");
}

void TestLabel()
{
    Scene scene;
    CSceneLabel label(&scene);
    label.Init();
    const auto normalMask = label.GetOsgNode()->getNodeMask();
    label.OpenLight(true);
    static_cast<ICommonSceneNode&>(label).AlwasOnTop(true);
    label.SetCanPick(true);
    const auto before = scene.resources.requests;
    scene.renderer.UpdateRender();
    Check(scene.resources.requests == before + 1,"label must commit common state once");
    Check((InstalledMask(label) & (LIGHTING_STATE | DEPTH_TEST_OFF)) ==
        (LIGHTING_STATE | DEPTH_TEST_OFF),"label must run common state processing");
    Check(label.PickID() != 0 && label.GetOsgNode()->getNodeMask() == PICK_MASK,
        "label picking");
    label.SetVisible(false);
    Check(!label.IsVisible() && label.GetOsgNode()->getNodeMask() == PICK_MASK,
        "label visibility setter must defer OSG mask mutation until the frame");
    label.SetCanPick(false);
    scene.renderer.UpdateRender();
    Check(label.PickID() == 0 && label.GetOsgNode()->getNodeMask() == 0,
        "hidden label pick disable");
    label.SetCanPick(true);
    scene.renderer.UpdateRender();
    Check(label.GetOsgNode()->getNodeMask() == 0,"hidden label pick enable");
    label.SetVisible(true);
    Check(label.IsVisible() && label.GetOsgNode()->getNodeMask() == 0,
        "showing a label must defer OSG mask restoration until the frame");
    scene.renderer.UpdateRender();
    Check(label.GetOsgNode()->getNodeMask() == PICK_MASK,"visible label pick mask restoration");
    label.SetCanPick(false);
    label.OpenLight(false);
    static_cast<ICommonSceneNode&>(label).AlwasOnTop(false);
    scene.renderer.UpdateRender();
    Check(label.GetOsgNode()->getNodeMask() == normalMask,"label normal mask restoration");
    Check((InstalledMask(label) & (LIGHTING_STATE | DEPTH_TEST_OFF)) == 0,
        "label common state removal");
}

void TestImageWithoutGeometry()
{
    Scene scene;
    ImageNode image(&scene);
    image.Init();
    image.SetVisible(false);
    image.SetCanPick(true);
    image.OpenLight(true);
    static_cast<ICommonSceneNode&>(image).AlwasOnTop(true);
    scene.renderer.UpdateRender();
    Check(image.GetOsgNode() == nullptr && image.PickID() == 0,
        "missing image must defer picking without a root node");
    Check((InstalledMask(image) & (LIGHTING_STATE | DEPTH_TEST_OFF)) ==
        (LIGHTING_STATE | DEPTH_TEST_OFF),"missing image must still process common state");

    image.SetImagePath("one");
    scene.renderer.UpdateRender();
    if(Check(image.GetOsgNode() != nullptr,"late image creation"))
    {
        Check(image.PickID() != 0 && image.GetOsgNode()->getNodeMask() == 0,
            "late image must acquire picking while remaining hidden");
        image.SetVisible(true);
        Check(image.IsVisible() && image.GetOsgNode()->getNodeMask() == 0,
            "late image show must defer OSG mask mutation until the frame");
        scene.renderer.UpdateRender();
        Check(image.GetOsgNode()->getNodeMask() == PICK_MASK,
            "late image must restore the pick mask when shown");
    }
}

void TestNotifyFileLifecycle()
{
    QTemporaryDir temporary;
    if(!Check(temporary.isValid(),"notify test temporary directory"))
    {
        return;
    }
    const QString logDirectory = temporary.path() + QDir::separator();
    const std::string directory = logDirectory.toStdString();
#ifdef Q_OS_WIN
    const QString logPath = temporary.filePath(QStringLiteral("notify.log"));
#else
    const QString logPath = temporary.filePath(QStringLiteral("notify.test.log"));
#endif
    QFile log(logPath);
    for(const char* marker : {"first", "second"})
    {
        {
            osg::ref_ptr<CMyNotify> handler = new CMyNotify(directory,"notify.test");
            handler->notify(osg::INFO,marker);
        }
        Check(log.open(QIODevice::ReadOnly) && log.readAll() == marker,
            "reopened notify log must contain the current marker");
        log.close();
    }

    const std::string missingDirectory = (temporary.path() + QStringLiteral("/missing/")).toStdString();
    {
        osg::ref_ptr<CMyNotify> failed = new CMyNotify(missingDirectory,"notify.test");
        failed->notify(osg::INFO,"ignored\n");
    }
}
}

#include "FactoryLifecycle.hpp"
#include "MemoryImages.hpp"
#include "FlashPixels.hpp"
#include "LinePixels.hpp"
#include "VisualPixels.hpp"

int main(int argc,char* argv[])
{
    QApplication application(argc,argv);
    const bool quickLifecycle = QCoreApplication::arguments().contains(QStringLiteral("--quick-lifecycle"));
    if((quickLifecycle || qEnvironmentVariable("NODEFRAME_OPENGL") == QStringLiteral("1")) &&
        qEnvironmentVariable("NODEFRAME_QT_SOFTWARE_GL") == QStringLiteral("1") &&
        !BootstrapQtSoftwareOpenGL()) return 1;
    if(quickLifecycle)
        return TestQuickLifecycle() ? 0 : 1;
    {
        TestDeadline deadline("render queue tests");
        TestRenderQueue();
    }
    {
        TestDeadline deadline("factory lifecycle tests");
        TestFactoryLifecycle();
    }
    if(qEnvironmentVariable("NODEFRAME_OPENGL") == QStringLiteral("1"))
    {
        QOffscreenSurface surface;
        QOpenGLContext context;
        if(!Check(context.create() && context.isValid(),"OpenGL preflight requires a valid default Qt context"))
            return 1;
        surface.setFormat(context.format());
        surface.create();
        if(!Check(surface.isValid() && context.makeCurrent(&surface),
            "OpenGL preflight requires a current default offscreen context")) return 1;
        const bool compatible = CheckCurrentOpenGLCompatibility(false);
        if(compatible)
        {
            TestFlashPixels();
            TestLinePixels();
            TestVisualPixels();
        }
        context.doneCurrent();
        if(!compatible) return 1;
    }
    Check(TestSceneLifecycle(),"real scene lifecycle");
    if(qEnvironmentVariableIsSet("NODEFRAME_PLUGIN_RUNTIME"))
    {
        const QtMessageHandler previous = qInstallMessageHandler(
            [](QtMsgType type,const QMessageLogContext& context,const QString& message) {
                std::cerr << qFormatLogMessage(type,context,message).toUtf8().constData()
                    << std::endl;
            });
        const bool pluginsPassed = TestPlugins();
        qInstallMessageHandler(previous);
        Check(pluginsPassed,"plugin and multi-scene lifecycle");
    }
    if(qEnvironmentVariableIsSet("NODEFRAME_MAP_RUNTIME"))
    {
        Check(TestMapSwitch(),"real map switching");
    }
    {
        TestDeadline deadline("resource cache tests");
        Check(TestResourceCache(),"resource cache");
    }
    TestMemoryImages();
    TestSensorFrame();
    TestSensorProperties();
    TestGeometryFrame();
    TestCommonAbilities();
    TestAtmosphereAndDepth();
    TestFlashSingleFrame();
    TestLodRetry();
    TestImages();
    TestLabel();
    TestImageWithoutGeometry();
    TestNotifyFileLifecycle();
    std::cout << "NodeFrame: " << failures << " failure(s)" << std::endl;
    return failures == 0 ? 0 : 1;
}

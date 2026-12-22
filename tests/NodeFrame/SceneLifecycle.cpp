#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <mutex>
#include <thread>
#include <vector>

#include <QDir>
#include <QCoreApplication>
#include <QEvent>
#include <QFileInfo>
#include <QMetaObject>
#include <QKeyEvent>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QOpenGLFramebufferObject>
#include <QOpenGLFunctions>
#include <QPointer>
#include <QSemaphore>
#include <QThread>
#include <QTemporaryDir>
#include <SceneGraph/IWindow.h>
#include <SceneGraph/IViewPort.h>
#include <Inner/IOsgViewPoint.h>
#include <osg/Camera>
#include <osgViewer/View>
#include <osgGA/OrbitManipulator>
#include "SceneCore/SceneGraph/SceneGraphManager.h"
#include "SceneCore/SceneGraph/QtSceneGraph.h"
#include "SceneCore/SceneGraph/QtRender.h"
#include "SceneCore/Window/QtWindow.h"
#include "SceneCore/Window/QtFBOWindow.h"
#include "FactoryValidation.hpp"

namespace
{
void LifecycleTimeout(const char* operation)
{
    std::cerr << "FAIL: scene lifecycle timeout: " << operation << std::endl;
    std::_Exit(EXIT_FAILURE);
}

// 不依赖 GUI 事件循环，连同步析构和线程退出中的死锁也能报告。
class LifecycleDeadline
{
public:
    explicit LifecycleDeadline(const char* operation):worker([this,operation] {
        std::unique_lock<std::mutex> lock(mutex);
        if(!changed.wait_for(lock,std::chrono::seconds(5),[this] { return finished; }))
        {
            LifecycleTimeout(operation);
        }
    }){}
    ~LifecycleDeadline()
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

void Wait(QSemaphore& semaphore,const char* operation)
{
    if(!semaphore.tryAcquire(1,5000))
    {
        LifecycleTimeout(operation);
    }
}

class LifecycleCall final:public RenderCall
{
public:
    void FrameCall() override
    {
        executionThread = QThread::currentThread();
        ++calls;
        entered.release();
        if(block)
        {
            Wait(release,"release active callback");
        }
        if(action)
        {
            action();
        }
    }

    std::atomic<unsigned> calls{0};
    QThread* executionThread{nullptr};
    QSemaphore entered;
    QSemaphore release;
    bool block{false};
    std::function<void()> action;
};

// 完成信号在 UpdateRender 返回后发出，包含执行计数释放这一边界。
bool PostUpdate(QtRender* render,QSemaphore& completed)
{
    return QMetaObject::invokeMethod(render,[render,&completed] {
        render->UpdateRender();
        completed.release();
    },Qt::QueuedConnection);
}

class RestoreDirectory
{
public:
    RestoreDirectory():original(QDir::currentPath()){}
    ~RestoreDirectory()
    {
        if(!QDir::setCurrent(original))
        {
            std::cerr << "FAIL: cannot restore NodeFrame working directory" << std::endl;
            std::_Exit(EXIT_FAILURE);
        }
    }

private:
    QString original;
};

// 回调只在 GUI 线程交付，保留副本用于检查后续帧和场景关闭后的生命周期。
class CaptureObserver final:public IViewPortMessageObserver
{
public:
    void EypePos(const ScenePos&) override { ++eyeCalls; }
    void LookDir(const ScenePos&) override { ++lookCalls; }
    void CaptureImage(const RGBAData* image) override
    {
        ownerThread = ownerThread && QThread::currentThread() == owner;
        if(!image || image->ByteSize() == 0)
        {
            valid = false;
            return;
        }
        RGBAData copy(*image);
        valid = valid && image->unDataSize == image->ByteSize() &&
            copy.ByteSize() == image->ByteSize() &&
            copy.unDataSize == copy.ByteSize() &&
            std::memcmp(copy.pRGBAData,image->pRGBAData,image->ByteSize()) == 0;
        independent = independent && copy.pRGBAData != image->pRGBAData;
        if(calls == 0)
        {
            retained = copy;
            bytes.assign(image->pRGBAData,image->pRGBAData + image->ByteSize());
        }
        independent = independent && retained.pRGBAData != image->pRGBAData;
        valid = valid && Preserved();
        latest.assign(image->pRGBAData,image->pRGBAData + image->ByteSize());
        ++calls;
    }

    bool Preserved() const
    {
        return !bytes.empty() && retained.ByteSize() == bytes.size() &&
            retained.unDataSize == bytes.size() && retained.pRGBAData &&
            std::memcmp(retained.pRGBAData,bytes.data(),bytes.size()) == 0;
    }

    QThread* owner{QThread::currentThread()};
    RGBAData retained;
    std::vector<unsigned char> bytes;
    std::vector<unsigned char> latest;
    unsigned calls{0};
    unsigned eyeCalls{0};
    unsigned lookCalls{0};
    bool ownerThread{true};
    bool valid{true};
    bool independent{true};
};

bool TestViewportRequests(QtRender* render,IWindow* window)
{
    LifecycleDeadline deadline("viewport request handoff and capture restart");
    bool passed = true;
    const auto expect = [&passed](bool value,const char* message) {
        if(!value) { passed = false; std::cerr << "FAIL: " << message << std::endl; }
    };
    auto viewport = window->GetMainViewPoint();
    auto extra = window->CreateViewPoint();
    if(!extra) return false;
    auto view = viewport->AsOsgViewPoint()->GetOsgView();
    auto otherView = extra->AsOsgViewPoint()->GetOsgView();
    auto object = dynamic_cast<QObject*>(viewport);
    auto camera = view->getCamera();
    auto otherCamera = otherView->getCamera();
    auto orbit = dynamic_cast<osgGA::OrbitManipulator*>(view->getCameraManipulator());
    auto otherOrbit = dynamic_cast<osgGA::OrbitManipulator*>(otherView->getCameraManipulator());
    if(!object || !orbit || !otherOrbit) { window->DeleteViewPoint(extra); return false; }
    QSemaphore drawn,returned;
    const auto connection = QObject::connect(render,&QtRender::RenderAFrame,render,
        [&] { drawn.release(); },Qt::DirectConnection);
    const auto frame = [&] {
        QThread::msleep(50); // 真实截图限频，重启前后均须有足够的 referenceTime 间隔。
        QCoreApplication::postEvent(render,new QEvent(static_cast<QEvent::Type>(RENDER_START)));
        Wait(drawn,"viewport request viewer frame");
        expect(PostUpdate(render,returned),"queue viewport frame return barrier");
        Wait(returned,"viewport request frame return");
    };
    const auto aspect = [](osg::Camera* target,double expected) {
        double fov,ratio,nearPlane,farPlane;
        return target->getProjectionMatrixAsPerspective(fov,ratio,nearPlane,farPlane) &&
            std::abs(ratio - expected) < 0.00001;
    };
    CameraViewPort wide{0,0,80,40},square{0,0,40,40},tall{0,0,40,80};
    viewport->SetViewPort(wide);
    extra->SetViewPort(square);
    viewport->SetProjectType(Perspective);
    extra->SetProjectType(Perspective);
    const auto savedSize = viewport->GetViewPort();
    SceneViewPoint request;
    request.stPos = ScenePos{1,2,3};
    request.fDistance = 200.0f;
    request.fAzimuth = 25.0f;
    request.fElev = 30.0f;
    SceneViewPoint otherRequest = request;
    otherRequest.stPos = ScenePos{7,8,9};
    otherRequest.fDistance = 700.0f;
    extra->SetViewPoint(otherRequest,0);
    extra->SetPortBackColor(SceneColor(1.0f,1.0f,1.0f,1.0f));
    const double oldDistance = orbit->getDistance();
    viewport->SetViewPoint(request,0);
    viewport->SetPortBackColor(SceneColor(0.2f,0.3f,0.4f,1.0f));
    expect(viewport->GetViewPoint() == request && viewport->GetViewPort() == wide &&
        extra->GetViewPort() == square && viewport->GetProjectType() == Perspective &&
        orbit->getDistance() == oldDistance,
        "viewport getters must expose the request before the render-thread handoff");
    frame();
    expect(aspect(camera,2.0) && aspect(otherCamera,1.0) &&
        camera->getViewport()->width() == 80 && camera->getViewport()->height() == 40,
        "independent real viewports must apply their own rectangles and perspective aspect");
    expect(JUDGE_FLOAT_EQUAL(orbit->getDistance(),request.fDistance) &&
        (orbit->getCenter() - osg::Vec3d(1,2,3)).length() < 0.0001 &&
        viewport->GetViewPoint() == request && camera->getClearColor() == osg::Vec4(0.2f,0.3f,0.4f,1.0f),
        "ordinary viewpoint and background must reach the real camera on the frame");
    expect(std::abs(osg::RadiansToDegrees(static_cast<double>(orbit->getHeading())) -
                    static_cast<double>(request.fAzimuth)) < 0.00001 &&
        std::abs(-osg::RadiansToDegrees(static_cast<double>(orbit->getElevation())) -
                    static_cast<double>(request.fElev)) < 0.00001,
        "ordinary camera heading and downward elevation must preserve the requested render direction");
    expect(extra->GetViewPoint() == otherRequest &&
        JUDGE_FLOAT_EQUAL(otherOrbit->getDistance(),otherRequest.fDistance),
        "extra viewport must retain its independent ordinary viewpoint");
    expect(otherCamera->getClearColor() == osg::Vec4(1.0f,1.0f,1.0f,1.0f),
        "first explicit white background request must reach the extra viewport camera");
    expect(std::abs(osg::RadiansToDegrees(static_cast<double>(otherOrbit->getHeading())) -
                    static_cast<double>(otherRequest.fAzimuth)) < 0.00001 &&
        std::abs(-osg::RadiansToDegrees(static_cast<double>(otherOrbit->getElevation())) -
                    static_cast<double>(otherRequest.fElev)) < 0.00001,
        "extra camera heading and downward elevation must preserve its independent render direction");
    const auto otherProjection = otherCamera->getProjectionMatrix();
    viewport->SetViewPort(tall); // 不重设投影类型，单独尺寸变化也必须更新投影。
    expect(viewport->GetViewPort() == tall && savedSize == wide,
        "viewport size query must return independent request snapshots");
    frame();
    expect(aspect(camera,0.5) && otherCamera->getProjectionMatrix() == otherProjection,
        "size-only change must update real aspect without changing another viewport");
    viewport->SetProjectType(Ortho);
    expect(viewport->GetProjectType() == Ortho,"projection getter must expose the latest request");
    frame();
    double left,right,bottom,top,nearPlane,farPlane;
    expect(camera->getProjectionMatrixAsOrtho(left,right,bottom,top,nearPlane,farPlane) &&
        std::abs((right-left)/(top-bottom)-0.5) < 0.00001,
        "orthographic projection must honor the latest viewport dimensions");

    SceneViewPoint home;
    home.stPos = ScenePos{4,5,6};
    home.fDistance = 300.0f;
    home.fElev = 35.0f;
    viewport->SetHomePoint(home);
    expect(viewport->GetHomePoint() == home,"home getter must immediately expose the requested home");
    const double distanceBeforeHome = orbit->getDistance();
    viewport->HomeViewPoint();
    expect(orbit->getDistance() == distanceBeforeHome,
        "home request must defer actual manipulator mutation until its render frame");
    frame();
    expect(JUDGE_FLOAT_EQUAL(orbit->getDistance(),home.fDistance) &&
        (orbit->getCenter() - osg::Vec3d(4,5,6)).length() < 0.0001 &&
        viewport->GetViewPoint() == home,
        "real HomeViewPoint must return to the configured home position and distance");
    viewport->SetViewPoint(request,0);
    frame();
    expect(JUDGE_FLOAT_EQUAL(orbit->getDistance(),request.fDistance) &&
        (orbit->getCenter()-osg::Vec3d(1,2,3)).length() < 0.0001 && viewport->GetViewPoint() == request,
        "home return regression must first move the actual view away from its configured home");
    viewport->HomeViewPoint(); // 不重设 HomePoint，必须使用之前保存的 Home。
    frame();
    expect(JUDGE_FLOAT_EQUAL(orbit->getDistance(),home.fDistance) &&
        (orbit->getCenter()-osg::Vec3d(4,5,6)).length() < 0.0001 && viewport->GetViewPoint() == home &&
        viewport->GetHomePoint() == home,
        "HomeViewPoint after moving away must restore the previously configured home");
    const auto savedHome = viewport->GetHomePoint();
    LifecycleCall blocked;
    blocked.block = true;
    render->SubMessage(&blocked);
    expect(PostUpdate(render,returned),"pause render callback for concurrent viewport requests");
    Wait(blocked.entered,"enter viewport request handoff barrier");
    std::thread writer([&] {
        viewport->SetViewPoint(request,0);
        viewport->SetViewPort(wide);
        viewport->SetProjectType(Perspective);
        viewport->SetPortBackColor(SceneColor(0.4f,0.3f,0.2f,1.0f));
        SceneViewPoint nextHome = home;
        nextHome.fDistance = 400.0f;
        viewport->SetHomePoint(nextHome);
    });
    writer.join();
    expect(viewport->GetViewPoint() == request && viewport->GetViewPort() == wide &&
        viewport->GetHomePoint().fDistance == 400.0f && savedHome == home,
        "concurrent setters must preserve complete request snapshots and prior query values");
    blocked.release.release();
    Wait(returned,"finish blocked viewport request callback");
    frame();
    expect(aspect(camera,2.0) && JUDGE_FLOAT_EQUAL(orbit->getDistance(),request.fDistance) &&
        camera->getClearColor() == osg::Vec4(0.4f,0.3f,0.2f,1.0f) &&
        otherCamera->getProjectionMatrix() == otherProjection && extra->GetViewPoint() == otherRequest,
        "concurrent viewport requests must converge on one frame without crossing viewports");

    CaptureObserver capture;
    viewport->SubMessage(&capture);
    viewport->BeginCapture();
    viewport->EndCapture();
    viewport->BeginCapture();
    frame();
    QCoreApplication::sendPostedEvents(object,QEvent::MetaCall);
    expect(capture.calls == 1 && capture.valid,
        "same-frame capture begin/end/begin must apply the final enabled intent");
    viewport->EndCapture();
    frame();
    QCoreApplication::sendPostedEvents(object,QEvent::MetaCall);
    expect(capture.calls == 1,"disabled capture must not produce an image on later frames");
    viewport->BeginCapture();
    frame();
    viewport->UnSubMessage(&capture);
    viewport->SubMessage(&capture);
    QCoreApplication::sendPostedEvents(object,QEvent::MetaCall);
    expect(capture.calls == 1,"restarted queued capture must not reach a replacement subscription");
    frame();
    QCoreApplication::sendPostedEvents(object,QEvent::MetaCall);
    expect(capture.calls == 2 && capture.valid,
        "capture restart must deliver the next real frame to the current subscription");
    viewport->EndCapture();
    viewport->UnSubMessage(&capture);
    QObject::disconnect(connection);
    expect(window->DeleteViewPoint(extra) && extra == nullptr,
        "request regression must release its extra real viewport");
    return passed;
}

class WindowObserver final:public IWindowMessageObserver
{
public:
    void KeyDown(int,int) override { ++calls; if(action) action(); }
    unsigned calls{};
    std::function<void()> action;
};

class ViewportObserver final:public IViewPortMessageObserver
{
public:
    void EypePos(const ScenePos&) override { ++calls; if(action) action(); }
    unsigned calls{};
    std::function<void()> action;
};

bool TestObserverLifecycle(IWindow* window)
{
    LifecycleDeadline deadline("real observer mutation and active unsubscribe");
    bool passed = true;
    const auto expect = [&passed](bool condition,const char* message) {
        if(!condition) { passed = false; std::cerr << "FAIL: " << message << std::endl; }
    };
    auto concrete = dynamic_cast<QtWindow*>(window);
    auto fbo = concrete ? concrete->GetOsgWindow() : nullptr;
    auto viewport = window ? window->GetMainViewPoint() : nullptr;
    auto object = dynamic_cast<QObject*>(viewport);
    if(!fbo || !object) return false;
    const auto key = [&] {
        QKeyEvent event(QEvent::KeyPress,Qt::Key_A,Qt::NoModifier,QStringLiteral("a"));
        fbo->KeyPress(&event);
    };
    WindowObserver first, sentinel, replaced, added;
    window->SubMessage(&first);
    window->SubMessage(&sentinel);
    window->SubMessage(&replaced);
    bool changed = false;
    first.action = [&] {
        if(changed) return;
        changed = true;
        window->UnSubMessage(&replaced);
        window->SubMessage(&replaced);
        window->SubMessage(&added);
    };
    // 哨兵保留旧版预先保存的 next；回归失败也不会解引用失效迭代器。
    key();
    expect(replaced.calls == 0 && added.calls == 0,
        "window dispatch must exclude replacement and newly added subscriptions");
    key();
    expect(replaced.calls == 1 && added.calls == 1,
        "next window event must reach both fresh subscriptions once");
    first.action = [&] { window->UnSubMessage(&first); };
    key();
    const auto selfCalls = first.calls;
    key();
    expect(first.calls == selfCalls,"window observer may unsubscribe itself");
    window->UnSubMessage(&first);
    window->UnSubMessage(&sentinel);
    window->UnSubMessage(&replaced);
    window->UnSubMessage(&added);

    ViewportObserver eyeFirst, eyeSentinel, eyeReplaced;
    viewport->SubMessage(&eyeFirst);
    viewport->SubMessage(&eyeSentinel);
    viewport->SubMessage(&eyeReplaced);
    changed = false;
    eyeFirst.action = [&] {
        if(changed) return;
        changed = true;
        viewport->UnSubMessage(&eyeReplaced);
        viewport->SubMessage(&eyeReplaced);
    };
    const auto eye = [&] {
        expect(QMetaObject::invokeMethod(object,"EyePos",Qt::DirectConnection,
            Q_ARG(double,1.0),Q_ARG(double,2.0),Q_ARG(double,3.0)),
            "invoke actual viewport eye-position delivery");
    };
    eye();
    expect(eyeReplaced.calls == 0,"viewport dispatch must reject replaced subscription");
    eye();
    expect(eyeReplaced.calls == 1,"next viewport position must reach fresh subscription");
    viewport->UnSubMessage(&eyeFirst);
    viewport->UnSubMessage(&eyeSentinel);
    viewport->UnSubMessage(&eyeReplaced);

    // 派发线程暂停在回调内，外部注销须等其退出；保留 next 哨兵以兼容旧版。
    WindowObserver active, tail;
    QSemaphore entered, release, removing, removed;
    active.action = [&] { entered.release(); Wait(release,"release window observer"); };
    window->SubMessage(&active);
    window->SubMessage(&tail);
    std::thread unsubscribe([&] {
        Wait(entered,"enter window observer");
        removing.release();
        window->UnSubMessage(&active);
        removed.release();
    });
    bool returnedEarly = false;
    std::thread unblock([&] {
        Wait(removing,"start external window unsubscribe");
        returnedEarly = removed.tryAcquire(1,50);
        release.release();
    });
    key(); // GUI 线程交付；辅助线程只控制超时与注销，不处理 GUI 消息。
    unblock.join();
    if(!returnedEarly) Wait(removed,"complete external window unsubscribe");
    unsubscribe.join();
    expect(!returnedEarly,"external unsubscribe must wait for the active window callback");
    key();
    expect(active.calls == 1,"external unsubscribe must prevent subsequent delivery");
    window->UnSubMessage(&tail);
    return passed;
}
}

bool TestSceneLifecycle()
{
    bool passed = true;
    const auto expect = [&passed](bool condition,const char* message) {
        if(!condition)
        {
            passed = false;
            std::cerr << "FAIL: " << message << std::endl;
        }
        return condition;
    };

    // GetExePath 的默认值为 "./"，只从本工程 Lib 加载本批插件。
    RestoreDirectory restoreDirectory;
    const QString library = qEnvironmentVariable("NODEFRAME_LIB");
    if(!expect(!library.isEmpty() && QDir::isAbsolutePath(library),
        "NODEFRAME_LIB must specify the absolute project Lib directory"))
    {
        return false;
    }
    const QDir directory(library);
    if(!expect(QFileInfo(directory.filePath("Plotd.dll")).isFile() &&
        QFileInfo(directory.filePath("Toold.dll")).isFile(),
        "project Lib must contain Plotd.dll and Toold.dll"))
    {
        return false;
    }

    {
        LifecycleDeadline deadline("missing plugins and same-manager retry");
        QTemporaryDir empty;
        RestoreDirectory restore;
        CSceneGraphManager manager;
        if(!expect(empty.isValid() && QDir::setCurrent(empty.path()),
            "enter temporary directory without scene plugins"))
        {
            return false;
        }
        ISceneGraph* scene = manager.CreateSceneGraph(ISceneGraph::SCENEGRAPH_USER);
        if(!expect(scene == nullptr,"missing plugins must fail scene creation") ||
            !expect(QDir::setCurrent(library),"restore project Lib for plugin retry"))
        {
            return false;
        }
        scene = manager.CreateSceneGraph(ISceneGraph::SCENEGRAPH_USER);
        if(!expect(scene != nullptr,"same manager must recover after restoring plugins"))
        {
            return false;
        }
        expect(manager.DeleteSceneGraph(scene) && scene == nullptr,
            "delete scene created by successful plugin retry");
    }
    if(!expect(QDir::setCurrent(library),"cannot enter project Lib directory"))
    {
        return false;
    }
    expect(TestFactoryValidation(),"real factory input validation and ownership");

    {
        LifecycleDeadline deadline("delete scene before Run");
        LifecycleCall pending;
        QSemaphore completed;
        CSceneGraphManager manager;
        ISceneGraph* scene = manager.CreateSceneGraph(ISceneGraph::SCENEGRAPH_USER);
        auto concrete = dynamic_cast<QtSceneGraph*>(scene);
        if(!expect(concrete != nullptr,"manager must create a real QtSceneGraph"))
        {
            return false;
        }
        auto render = dynamic_cast<QtRender*>(scene->SceneGraphRender());
        QThread* thread = concrete->GetRenderThread();
        if(!expect(render != nullptr && thread != nullptr,
            "scene must own a real renderer and render thread"))
        {
            return false;
        }
        QPointer<QtRender> renderGuard(render);
        QPointer<QThread> threadGuard(thread);
        expect(TestObserverLifecycle(scene->GetMainWindow()),
            "real window and viewport observer lifecycle");
        expect(!thread->isRunning(),"scene thread must remain stopped before Run");
        scene->SceneGraphRender()->SubMessage(&pending);
        if(!expect(PostUpdate(render,completed),"queue update before Run"))
        {
            return false;
        }
        expect(manager.DeleteSceneGraph(scene),"delete scene before Run");
        expect(scene == nullptr,"owner-thread deletion must clear the scene pointer");
        expect(renderGuard.isNull() && threadGuard.isNull(),
            "deletion before Run must destroy renderer and thread synchronously");
        expect(pending.calls.load() == 0,
            "deletion before Run must cancel pending business callbacks");
        expect(pending.Retire(),"cancelled callback must be reclaimable");
    }

    {
        LifecycleDeadline deadline("running scene deletion and callback retirement");
        LifecycleCall active;
        LifecycleCall pending;
        QSemaphore completed;
        CSceneGraphManager manager;
        ISceneGraph* scene = manager.CreateSceneGraph(ISceneGraph::SCENEGRAPH_USER);
        auto concrete = dynamic_cast<QtSceneGraph*>(scene);
        if(!expect(concrete != nullptr,"recreate scene after deletion"))
        {
            return false;
        }
        auto render = dynamic_cast<QtRender*>(scene->SceneGraphRender());
        QThread* thread = concrete->GetRenderThread();
        if(!expect(render != nullptr && thread != nullptr,"recreated render resources"))
        {
            return false;
        }
        QPointer<QtRender> renderGuard(render);
        QPointer<QThread> threadGuard(thread);
        scene->Run();
        scene->Run();
        expect(concrete->GetRenderThread() == thread && render->thread() == thread,
            "repeated Run must retain the same render thread and renderer affinity");

        // 只派发更新，不调用 OSG frame，也不显示窗口或驱动 GUI 绘制事件。
        active.block = true;
        active.m_bCallOne = false;
        render->SubMessage(&active);
        if(!expect(PostUpdate(render,completed),"queue real render-thread update"))
        {
            return false;
        }
        Wait(active.entered,"enter real render-thread callback");
        expect(thread->isRunning() && active.executionThread == thread &&
            active.executionThread != QThread::currentThread(),
            "callback must execute on the actual scene render thread");
        expect(!active.Retire() && !active.Retire(),
            "owner must keep an executing callback alive after retirement");
        active.release.release();
        Wait(completed,"finish retired callback dispatch");
        expect(active.Retire(),"callback must become reclaimable after dispatch returns");
        render->SubMessage(&active);
        if(!expect(PostUpdate(render,completed),"check retired subscription"))
        {
            return false;
        }
        Wait(completed,"dispatch after callback retirement");
        expect(active.calls.load() == 1,"retired continuous callback must never run again");

        IWindow* mainWindow = scene->GetMainWindow();
        if(!expect(mainWindow != nullptr &&
            manager.FindSceneGraph(mainWindow) == scene,"real main window ownership"))
        {
            return false;
        }
        IWindow* child = scene->CreateNewWindow();
        if(!expect(child != nullptr && child != mainWindow &&
            scene->ContainWindow(child) && manager.FindSceneGraph(child) == scene,
            "create and find a real child window"))
        {
            return false;
        }
        IViewPort* mainViewport = child->GetMainViewPoint();
        IViewPort* extra = child->CreateViewPoint();
        if(!expect(mainViewport != nullptr && extra != nullptr && extra != mainViewport,
            "create a real additional viewport"))
        {
            return false;
        }
        expect(child->DeleteViewPoint(extra) && extra == nullptr,
            "delete additional viewport and clear its pointer");
        expect(child->CreateViewPoint() != nullptr,"recreate viewport after removal");
        expect(scene->DeleteWindow(child) && child == nullptr,
            "delete child window and its remaining viewports");
        child = scene->CreateNewWindow();
        if(!expect(child != nullptr && child->CreateViewPoint() != nullptr,
            "recreate child window and viewport"))
        {
            return false;
        }
        if(!expect(PostUpdate(render,completed),"update after window changes"))
        {
            return false;
        }
        Wait(completed,"render-thread update after window changes");

        // 线程仍在运行，未派发的业务回调必须被同步关闭过程撤销。
        render->SubMessage(&pending);
        expect(thread->isRunning(),"scene must still be running when deleted");
        expect(manager.DeleteSceneGraph(scene),"delete a running scene on its owner thread");
        expect(scene == nullptr && renderGuard.isNull() && threadGuard.isNull(),
            "running-scene deletion must finish renderer and thread destruction");
        expect(pending.calls.load() == 0 && pending.Retire(),
            "running-scene deletion must cancel pending callbacks");
    }

    for(unsigned iteration = 0; iteration != 2; ++iteration)
    {
        LifecycleDeadline deadline("HUD cleanup before Run");
        CSceneGraphManager manager;
        ISceneGraph* scene = manager.CreateSceneGraph(ISceneGraph::SCENEGRAPH_USER);
        auto concrete = dynamic_cast<QtSceneGraph*>(scene);
        if(!expect(concrete != nullptr && scene->GetPlot() && scene->GetTool(),
            "HUD test must have live scene factories"))
        {
            return false;
        }
        QPointer<QtSceneGraph> sceneGuard(concrete);
        QPointer<QtRender> renderGuard(
            dynamic_cast<QtRender*>(scene->SceneGraphRender()));
        QPointer<QThread> threadGuard(concrete->GetRenderThread());
        IWindow* window = scene->GetMainWindow();
        if(!expect(window && window->GetMainViewPoint() &&
            window->GetMainViewPoint()->GetHud(),"create main HUD before Run"))
        {
            return false;
        }
        IViewPort* extra = window->CreateViewPoint();
        IWindow* child = scene->CreateNewWindow();
        if(!expect(extra && extra->GetHud() && child &&
            child->GetMainViewPoint() && child->GetMainViewPoint()->GetHud(),
            "create extra viewport and child-window HUDs before Run"))
        {
            return false;
        }
        extra = child->CreateViewPoint();
        if(!expect(extra && extra->GetHud(),"create child extra-viewport HUD before Run"))
        {
            return false;
        }
        expect(manager.DeleteSceneGraph(scene) && scene == nullptr,
            "delete HUD-owning scene without Run");
        expect(sceneGuard.isNull() && renderGuard.isNull() && threadGuard.isNull(),
            "HUDs must be released before their scene factories and render resources");
    }

    for(unsigned iteration = 0; iteration != 2; ++iteration)
    {
        LifecycleDeadline deadline("scene deletion requested inside its render callback");
        LifecycleCall request;
        QSemaphore returned;
        std::atomic<unsigned> stopped{0};
        bool accepted = false;
        bool cleared = false;
        CSceneGraphManager manager;
        ISceneGraph* scene = manager.CreateSceneGraph(ISceneGraph::SCENEGRAPH_USER);
        auto concrete = dynamic_cast<QtSceneGraph*>(scene);
        auto render = concrete ?
            dynamic_cast<QtRender*>(scene->SceneGraphRender()) : nullptr;
        if(!expect(render && concrete->GetRenderThread(),
            "create or rebuild scene for render-thread deletion"))
        {
            return false;
        }
        QPointer<QtSceneGraph> sceneGuard(concrete);
        QPointer<QtRender> renderGuard(render);
        QPointer<QThread> threadGuard(concrete->GetRenderThread());
        QObject::connect(concrete->GetRenderThread(),&QThread::finished,
            &manager,[&stopped] { ++stopped; },Qt::DirectConnection);
        request.action = [&manager,scene,&accepted,&cleared] {
            ISceneGraph* target = scene;
            accepted = manager.DeleteSceneGraph(target);
            cleared = target == nullptr;
        };
        scene->Run();
        // 先等启动空帧结束，保证删除请求由指定的业务回调发起。
        if(!expect(PostUpdate(render,returned),"queue startup barrier for self-deletion"))
        {
            return false;
        }
        Wait(returned,"startup barrier for self-deletion");
        render->SubMessage(&request);
        if(!expect(PostUpdate(render,returned),"queue self-deletion callback"))
        {
            return false;
        }
        Wait(returned,"return safely from render-thread deletion request");
        expect(accepted && cleared && request.calls.load() == 1 && request.Retire(),
            "render callback deletion request must return safely and clear its local pointer");
        expect(!sceneGuard.isNull() && !renderGuard.isNull() && !threadGuard.isNull(),
            "render callback must defer destruction to the scene owner");
        // 只处理该场景的排队请求，不驱动窗口绘制事件。
        if(!sceneGuard.isNull())
        {
            QCoreApplication::sendPostedEvents(sceneGuard.data(),QEvent::MetaCall);
        }
        expect(sceneGuard.isNull() && renderGuard.isNull() && threadGuard.isNull() &&
            stopped.load() == 1,
            "owner must destroy the requested scene and finish its thread exactly once");
        // owner 的旧裸指针没有参与异步请求，销毁确认后不再使用。
        scene = nullptr;
    }

    QPointer<QtRender> remainingRender;
    QPointer<QThread> remainingThread;
    LifecycleCall continuous;
    QSemaphore completed;
    {
        LifecycleDeadline deadline("manager destruction with a running scene");
        // 回调和完成信号比管理器活得更久，析构期间仍可安全检查。
        CSceneGraphManager manager;
        ISceneGraph* scene = manager.CreateSceneGraph(ISceneGraph::SCENEGRAPH_USER);
        auto concrete = dynamic_cast<QtSceneGraph*>(scene);
        if(!expect(concrete != nullptr,"create scene after running-scene deletion"))
        {
            return false;
        }
        auto render = dynamic_cast<QtRender*>(scene->SceneGraphRender());
        if(!expect(render != nullptr && concrete->GetRenderThread() != nullptr,
            "manager-owned scene render resources"))
        {
            return false;
        }
        remainingRender = render;
        remainingThread = concrete->GetRenderThread();
        IWindow* child = scene->CreateNewWindow();
        if(!expect(child != nullptr && child->CreateViewPoint() != nullptr,
            "manager-owned child window and viewport"))
        {
            return false;
        }
        continuous.m_bCallOne = false;
        render->SubMessage(&continuous);
        scene->Run();
        scene->Run();
        if(!expect(PostUpdate(render,completed),"dispatch manager-owned callback"))
        {
            return false;
        }
        Wait(completed,"manager-owned callback completion");
        expect(continuous.calls.load() == 1 &&
            continuous.executionThread == concrete->GetRenderThread(),
            "manager-owned callback must execute on its real render thread");
        // 不显式删除场景，验证管理器回收运行线程、窗口和持续订阅。
    }
    expect(remainingRender.isNull() && remainingThread.isNull(),
        "manager destruction must synchronously destroy remaining render resources");
    expect(continuous.calls.load() == 1 && continuous.Retire(),
        "manager destruction must cancel continuous rescheduling");

    if(qEnvironmentVariable("NODEFRAME_OPENGL") == "1")
    {
        LifecycleDeadline deadline("explicit offscreen OpenGL validation");
        QOffscreenSurface surface;
        QOpenGLContext shared;
        if(!expect(shared.create() && shared.isValid(),
            "NODEFRAME_OPENGL=1 requires a valid native OpenGL context"))
        {
            return false;
        }
        surface.setFormat(shared.format());
        surface.create();
        if(!expect(surface.isValid() && shared.makeCurrent(&surface),
            "native offscreen sharing surface must support makeCurrent"))
        {
            return false;
        }
        const bool supported = QOpenGLFramebufferObject::hasOpenGLFramebufferObjects();
        shared.doneCurrent();
        if(!expect(supported,"explicit OpenGL validation requires framebuffer objects"))
        {
            return false;
        }

        for(unsigned iteration = 0; iteration != 2; ++iteration)
        {
            QSemaphore finished;
            QSemaphore frameFinished;
            LifecycleCall frameCall;
            CSceneGraphManager manager;
            ISceneGraph* scene = manager.CreateSceneGraph(ISceneGraph::SCENEGRAPH_USER);
            auto concrete = dynamic_cast<QtSceneGraph*>(scene);
            auto render = concrete ?
                dynamic_cast<QtRender*>(scene->SceneGraphRender()) : nullptr;
            auto window = scene ? dynamic_cast<QtWindow*>(scene->GetMainWindow()) : nullptr;
            if(!expect(render && window && concrete->GetRenderThread(),
                "create real scene and window for offscreen OpenGL"))
            {
                return false;
            }
            QPointer<QtRender> renderGuard(render);
            QPointer<QThread> threadGuard(concrete->GetRenderThread());
            osg::ref_ptr<QtFBOWindow> fbo = window->GetOsgWindow();
            if(!expect(fbo.valid(),"real QtWindow must own a QtFBOWindow"))
            {
                return false;
            }
            scene->Run();
            if(!expect(PostUpdate(render,finished),"queue empty-frame OpenGL barrier"))
            {
                return false;
            }
            Wait(finished,"finish startup frame before initializing OpenGL");
            // GUI 创建离屏表面和共享上下文，随后仅在实际渲染线程使用。
            fbo->InitSurface(concrete->GetRenderThread());
            if(!expect(fbo->InitContext(&shared) && fbo->IsInit(),
                "initialize real shared QtFBOWindow context"))
            {
                return false;
            }

            bool valid = true;
            GLuint textures[2] = {0,0};
            QPointer<QOpenGLContext> contextGuard;
            if(!expect(QMetaObject::invokeMethod(render,[&] {
                for(unsigned frame = 0; frame != 2; ++frame)
                {
                    if(!fbo->makeCurrentImplementation())
                    {
                        valid = false;
                        break;
                    }
                    QOpenGLContext* current = QOpenGLContext::currentContext();
                    contextGuard = current;
                    if(!current)
                    {
                        valid = false;
                        break;
                    }
                    QOpenGLFunctions* functions = current->functions();
                    const bool framebuffer =
                        functions->glCheckFramebufferStatus(GL_FRAMEBUFFER) ==
                        GL_FRAMEBUFFER_COMPLETE;
                    functions->glClearColor(0.25f,0.5f,0.75f,1.0f);
                    functions->glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
                    fbo->swapBuffersImplementation();
                    textures[frame] = fbo->GetFBOTextureID();
                    const bool frameValid =
                        current->thread() == concrete->GetRenderThread() &&
                        QThread::currentThread() == concrete->GetRenderThread() &&
                        QOpenGLContext::areSharing(current,&shared) &&
                        framebuffer && fbo->getDefaultFboId() != 0 &&
                        textures[frame] != 0 &&
                        functions->glIsTexture(textures[frame]) == GL_TRUE &&
                        fbo->GetFBOSize() == fbo->GetWinSize() &&
                        functions->glGetError() == GL_NO_ERROR;
                    const bool released = fbo->releaseContextImplementation();
                    valid = valid && frameValid && released &&
                        QOpenGLContext::currentContext() == nullptr;
                }
                finished.release();
            },Qt::QueuedConnection),"queue actual worker-thread FBO operations"))
            {
                return false;
            }
            Wait(finished,"worker-thread FBO render, swap and context release");
            expect(valid && textures[0] != textures[1],
                "real shared FBOs must render, alternate textures and release their context");
            // 真实 viewer.frame 接入已初始化视口，并覆盖 OSG 工作线程退出。
            IViewPort* viewport = window->GetMainViewPoint();
            QObject* viewportObject = dynamic_cast<QObject*>(viewport);
            auto view = viewport && viewport->AsOsgViewPoint() ?
                viewport->AsOsgViewPoint()->GetOsgView() : nullptr;
            CaptureObserver capture;
            if(!expect(viewportObject && view && view->getCamera() &&
                viewport->SubMessage(&capture),
                "subscribe screenshot observer through the real viewport interface"))
            {
                return false;
            }
            view->getCamera()->setClearColor(osg::Vec4(0.8f,0.1f,0.2f,1.0f));
            viewport->BeginCapture();
            bool frameThreadCorrect = false;
            const auto connection = QObject::connect(render,&QtRender::RenderAFrame,
                render,[&] {
                    frameThreadCorrect = QThread::currentThread() == render->thread();
                    frameFinished.release();
                },Qt::DirectConnection);
            render->SubMessage(&frameCall);
            QCoreApplication::postEvent(render,
                new QEvent(static_cast<QEvent::Type>(RENDER_START)));
            Wait(frameFinished,"actual OSG frame completion");
            expect(capture.calls == 0,
                "first screenshot delivery must remain queued until GUI events are dispatched");
            expect(frameThreadCorrect && frameCall.calls.load() == 1 &&
                frameCall.executionThread == concrete->GetRenderThread() &&
                frameCall.Retire(),
                "actual OSG frame must execute its one-shot callback once on the render thread");
            // 两帧都完成后才交付截图，验证排队字节不借用渲染端复用的缓冲。
            view->getCamera()->setClearColor(osg::Vec4(0.1f,0.7f,0.3f,1.0f));
            // 后续截图要求帧 referenceTime 至少间隔 0.04 秒，避免快 GPU 跳过第二次截图。
            QThread::msleep(50);
            QCoreApplication::postEvent(render,
                new QEvent(static_cast<QEvent::Type>(RENDER_START)));
            Wait(frameFinished,"second actual OSG screenshot frame");
            expect(capture.calls == 0,
                "both screenshots must remain queued after the second rendered frame");
            QCoreApplication::sendPostedEvents(viewportObject,QEvent::MetaCall);
            expect(capture.calls == 2 && capture.valid && capture.ownerThread &&
                capture.independent && capture.Preserved() && capture.latest != capture.bytes,
                "both queued screenshots must cross threads with distinct owned pixels and preserve the first copy");

            const auto eyeBeforeReplacement = capture.eyeCalls;
            const auto lookBeforeReplacement = capture.lookCalls;
            expect(eyeBeforeReplacement != 0 && lookBeforeReplacement != 0,
                "real viewer frames must queue both eye and look position notifications");
            QThread::msleep(50);
            QCoreApplication::postEvent(render,
                new QEvent(static_cast<QEvent::Type>(RENDER_START)));
            Wait(frameFinished,"queue screenshot before observer replacement");
            expect(viewport->UnSubMessage(&capture) && viewport->SubMessage(&capture),
                "replace screenshot subscription at the same address");
            QCoreApplication::sendPostedEvents(viewportObject,QEvent::MetaCall);
            expect(capture.calls == 2,
                "already queued screenshot must not reach replacement subscription");
            expect(capture.eyeCalls == eyeBeforeReplacement &&
                capture.lookCalls == lookBeforeReplacement,
                "queued eye and look notifications must not reach replacement subscription");
            QThread::msleep(50);
            QCoreApplication::postEvent(render,
                new QEvent(static_cast<QEvent::Type>(RENDER_START)));
            Wait(frameFinished,"fresh screenshot after observer replacement");
            QCoreApplication::sendPostedEvents(viewportObject,QEvent::MetaCall);
            expect(capture.calls == 3 && capture.valid && capture.Preserved(),
                "next actual screenshot must reach the fresh subscription once");
            expect(capture.eyeCalls > eyeBeforeReplacement &&
                capture.lookCalls > lookBeforeReplacement,
                "next actual frame must deliver fresh eye and look notifications");
            QObject::disconnect(connection);
            viewport->EndCapture();
            expect(viewport->UnSubMessage(&capture),
                "unsubscribe screenshot observer before scene shutdown");
            if(iteration == 0)
                expect(TestViewportRequests(render,window),"real viewport request and capture lifecycle");
            expect(manager.DeleteSceneGraph(scene) && scene == nullptr,
                "close scene containing initialized OpenGL resources");
            expect(capture.Preserved(),
                "copied screenshot pixels must remain valid after scene destruction");
            expect(renderGuard.isNull() && threadGuard.isNull() && contextGuard.isNull(),
                "OpenGL shutdown must destroy the worker context and render thread");
            expect(fbo->IsClosing() && !fbo->IsInit() &&
                fbo->GetFBOTextureID() == 0 && fbo->getDefaultFboId() == 0 &&
                !fbo->makeCurrentImplementation() &&
                !fbo->releaseContextImplementation() && !fbo->InitContext(&shared),
                "closed QtFBOWindow must release graphics and reject context reuse");
            if(!expect(shared.makeCurrent(&surface),
                "sharing context must remain usable after scene shutdown"))
            {
                return false;
            }
            QOpenGLFunctions* functions = shared.functions();
            const bool deleted = textures[0] != 0 && textures[1] != 0 &&
                functions->glIsTexture(textures[0]) == GL_FALSE &&
                functions->glIsTexture(textures[1]) == GL_FALSE;
            shared.doneCurrent();
            expect(deleted,"scene shutdown must delete both shared FBO textures");
            // 最后一份 OSG 引用也在 GUI 线程释放，销毁离屏表面。
            fbo = nullptr;
        }
        if(passed)
        {
            std::cout << "NodeFrame OpenGL: PASS (8 lifecycle frames + 11 viewport frames, queued screenshots, observer replacement, FBO recreation and shutdown)"
                << std::endl;
        }
    }
    return passed;
}

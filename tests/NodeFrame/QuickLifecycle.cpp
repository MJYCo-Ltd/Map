#include <cmath>
#include <iostream>
#include <memory>

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEvent>
#include <QFile>
#include <QImage>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QOpenGLFunctions>
#include <QOpenGLFramebufferObject>
#include <QQuickRenderControl>
#include <QQuickWindow>
#include <QSurfaceFormat>
#include <QThread>
#include <QVersionNumber>
#include <QTimer>
#include "../../SceneCore/Window/Qml/QtOsgRenderer.h"
#include "../../SceneCore/SceneGraph/QtSceneGraph.h"
#if QT_VERSION >= QT_VERSION_CHECK(6,0,0)
#include <QQuickGraphicsDevice>
#include <QQuickRenderTarget>
#endif

#include <ISceneCore.h>
#include <Inner/IOsgSceneNode.h>
#include <Plot/IPlot.h>
#include <Plot/SceneShape/IPoint.h>
#include <Qml/QtOsgItem.h>
#include <SceneGraph/IViewPort.h>
#include <SceneGraph/IWindow.h>
#include <osg/GraphicsContext>
#include <osgViewer/GraphicsWindow>
#include <osgEarth/Registry>
#include <osgEarth/Capabilities>

#ifdef _MSC_VER
#pragma comment(lib,"opengl32.lib")
#endif
#if defined(Q_OS_WIN) && defined(_MSC_VER)
#include <qt_windows.h>
#pragma comment(lib,"user32.lib")
#endif

bool BootstrapQtSoftwareOpenGL()
{
#if defined(Q_OS_WIN) && defined(_MSC_VER)
    auto fail = [](const char* stage) {
        std::cerr << "FAIL: Qt software GL bootstrap: " << stage << " Win32 error=" << GetLastError() << std::endl;
        return false;
    };
    const auto library = GetModuleHandleW(L"opengl32.dll");
    if(!library) return fail("isolated opengl32.dll is not loaded");
    using ChooseFormat = int (WINAPI*)(HDC,const PIXELFORMATDESCRIPTOR*);
    using DescribeFormat = int (WINAPI*)(HDC,int,UINT,PIXELFORMATDESCRIPTOR*);
    using SetFormat = BOOL (WINAPI*)(HDC,int,const PIXELFORMATDESCRIPTOR*);
    const auto choose = reinterpret_cast<ChooseFormat>(GetProcAddress(library,"wglChoosePixelFormat"));
    const auto describe = reinterpret_cast<DescribeFormat>(GetProcAddress(library,"wglDescribePixelFormat"));
    const auto set = reinterpret_cast<SetFormat>(GetProcAddress(library,"wglSetPixelFormat"));
    const auto create = reinterpret_cast<decltype(&wglCreateContext)>(GetProcAddress(library,"wglCreateContext"));
    const auto makeCurrent = reinterpret_cast<decltype(&wglMakeCurrent)>(GetProcAddress(library,"wglMakeCurrent"));
    const auto destroy = reinterpret_cast<decltype(&wglDeleteContext)>(GetProcAddress(library,"wglDeleteContext"));
    const auto current = reinterpret_cast<decltype(&wglGetCurrentContext)>(GetProcAddress(library,"wglGetCurrentContext"));
    const auto resolve = reinterpret_cast<decltype(&wglGetProcAddress)>(GetProcAddress(library,"wglGetProcAddress"));
    if(!choose || !describe || !set || !create || !makeCurrent || !destroy || !current || !resolve)
        return fail("software DLL does not provide its native WGL entry points");
    struct NativeBootstrap
    {
        decltype(&wglMakeCurrent) makeCurrent;
        decltype(&wglDeleteContext) destroy;
        HWND window{};
        HDC dc{};
        HGLRC legacy{},core{};
        ~NativeBootstrap()
        {
            makeCurrent(nullptr,nullptr);
            if(core) destroy(core);
            if(legacy) destroy(legacy);
            if(dc) ReleaseDC(window,dc);
            if(window) DestroyWindow(window);
        }
    } native{makeCurrent,destroy};
    native.window = CreateWindowExW(0,L"STATIC",L"NodeFrame software GL bootstrap",WS_POPUP,
        0,0,32,32,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    if(!native.window || !(native.dc = GetDC(native.window))) return fail("create hidden native bootstrap surface");
    PIXELFORMATDESCRIPTOR requested{};
    requested.nSize = sizeof(requested);
    requested.nVersion = 1;
    requested.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    requested.iPixelType = PFD_TYPE_RGBA;
    requested.cColorBits = 24;
    requested.cAlphaBits = 8;
    requested.cDepthBits = 24;
    requested.cStencilBits = 8;
    const int pixelFormat = choose(native.dc,&requested);
    PIXELFORMATDESCRIPTOR actual{};
    if(!pixelFormat || !describe(native.dc,pixelFormat,sizeof(actual),&actual) ||
        !set(native.dc,pixelFormat,&actual)) return fail("choose and set pixel format through software WGL exports");
    native.legacy = create(native.dc);
    if(!native.legacy || !makeCurrent(native.dc,native.legacy)) return fail("make temporary native context current");
    using CreateCore = HGLRC (WINAPI*)(HDC,HGLRC,const int*);
    const auto createCore = reinterpret_cast<CreateCore>(resolve("wglCreateContextAttribsARB"));
    if(!createCore) return fail("resolve wglCreateContextAttribsARB");
    const int attributes[]{0x2091,3,0x2092,3,0x9126,1,0};
    native.core = createCore(native.dc,nullptr,attributes);
    if(!native.core || !makeCurrent(native.dc,native.core)) return fail("create and activate actual native GL 3.3 core");
    const QByteArray version(reinterpret_cast<const char*>(::glGetString(GL_VERSION)));
    GLint profile = 0;
    ::glGetIntegerv(0x9126,&profile);
    if(QVersionNumber::fromString(QString::fromLatin1(version)) < QVersionNumber(3,3) || !(profile & 1))
        return fail("native context did not actually provide desktop GL 3.3 core");
    {
        auto original = osg::GraphicsContext::getWindowingSystemInterface();
        if(!original || current() != native.core) return fail("prepare osgEarth query on the actual native core context");
        struct CurrentContextWSI final:osg::GraphicsContext::WindowingSystemInterface
        {
            CurrentContextWSI(WindowingSystemInterface* delegate,HGLRC expected,decltype(&wglGetCurrentContext) current):
                original(delegate),expected(expected),current(current) { setName(delegate->getName()); }
            unsigned int getNumScreens(const osg::GraphicsContext::ScreenIdentifier& screen) override
                { return original->getNumScreens(screen); }
            void getScreenSettings(const osg::GraphicsContext::ScreenIdentifier& screen,
                osg::GraphicsContext::ScreenSettings& settings) override { original->getScreenSettings(screen,settings); }
            void enumerateScreenSettings(const osg::GraphicsContext::ScreenIdentifier& screen,
                osg::GraphicsContext::ScreenSettingsList& settings) override { original->enumerateScreenSettings(screen,settings); }
            osg::GraphicsContext* createGraphicsContext(osg::GraphicsContext::Traits* traits) override
            {
                if(current() != expected) return nullptr;
                ++created;
                return new osgViewer::GraphicsWindowEmbedded(traits);
            }
            osg::ref_ptr<WindowingSystemInterface> original;
            HGLRC expected;
            decltype(&wglGetCurrentContext) current;
            unsigned created{0};
        };
        auto systems = osg::GraphicsContext::getWindowingSystemInterfaces();
        auto& interfaces = systems->getInterfaces();
        struct RestoreInterfaces
        {
            osg::GraphicsContext::WindowingSystemInterfaces::Interfaces& interfaces;
            osg::GraphicsContext::WindowingSystemInterfaces::Interfaces previous;
            ~RestoreInterfaces() { interfaces.swap(previous); }
        } restore{interfaces,interfaces};
        osg::ref_ptr<CurrentContextWSI> adapter = new CurrentContextWSI(original,native.core,current);
        interfaces.insert(interfaces.begin(),adapter.get());
        // Query genuine driver capabilities once, before worker threads or Qt probes.
        const auto& capabilities = osgEarth::Registry::instance()->getCapabilities();
        std::cout << "NodeFrame software GL osgEarth: version=" << capabilities.getVersion()
                  << " GLSL=" << capabilities.getGLSLVersionInt() << " core=" << capabilities.isCoreProfile()
                  << " embeddedProbes=" << adapter->created << std::endl;
        if(!adapter->created || current() != native.core || capabilities.getGLSLVersionInt() < 330)
            return fail("osgEarth capability query did not use the actual GLSL 3.30+ core context");
    }
    QSurfaceFormat format = QSurfaceFormat::defaultFormat();
    format.setVersion(3,3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    format.setDepthBufferSize(24);
    format.setStencilBufferSize(8);
    QSurfaceFormat::setDefaultFormat(format);
    // Qt's first WGL capability probe must observe the real native core context.
    QOpenGLContext probe;
    probe.setFormat(format);
    if(!probe.create() || !probe.isValid() || probe.format().majorVersion() < 3 ||
        (probe.format().majorVersion() == 3 && probe.format().minorVersion() < 3) ||
        probe.format().profile() != QSurfaceFormat::CoreProfile)
        return fail("Qt did not initialize with actual desktop GL 3.3 core support");
    std::cout << "NodeFrame software GL bootstrap: native=" << version.constData()
              << " Qt=" << probe.format().majorVersion() << '.' << probe.format().minorVersion() << std::endl;
    return true;
#else
    std::cerr << "FAIL: Qt software GL bootstrap requires the Windows MSVC test environment" << std::endl;
    return false;
#endif
}

bool CheckCurrentOpenGLCompatibility(bool requireQuick33)
{
    auto context = QOpenGLContext::currentContext();
    if(!context)
    {
        std::cerr << "FAIL: OpenGL preflight requires a current Qt context" << std::endl;
        return false;
    }
    // Qt's dynamic GL backend can differ from the global entry points used by OSG.
    auto functions = context->functions();
    const QByteArray qtVersion(reinterpret_cast<const char*>(functions->glGetString(GL_VERSION)));
    const QByteArray qtVendor(reinterpret_cast<const char*>(functions->glGetString(GL_VENDOR)));
    const QByteArray qtRenderer(reinterpret_cast<const char*>(functions->glGetString(GL_RENDERER)));
    const QByteArray osgVersion(reinterpret_cast<const char*>(::glGetString(GL_VERSION)));
    const QByteArray osgVendor(reinterpret_cast<const char*>(::glGetString(GL_VENDOR)));
    const QByteArray osgRenderer(reinterpret_cast<const char*>(::glGetString(GL_RENDERER)));
    const char* scope = requireQuick33 ? "Quick" : "NodeFrame";
    std::cerr << scope << " Qt GL: version=" << (qtVersion.isEmpty() ? "<no current context>" : qtVersion.constData())
              << " vendor=" << qtVendor.constData() << " renderer=" << qtRenderer.constData() << std::endl;
    std::cerr << scope << " OSG global GL: version=" << (osgVersion.isEmpty() ? "<no current context>" : osgVersion.constData())
              << " vendor=" << osgVendor.constData() << " renderer=" << osgRenderer.constData() << std::endl;
    const bool sameImplementation = !qtVersion.isEmpty() && !osgVersion.isEmpty() &&
        qtVersion == osgVersion && qtVendor == osgVendor && qtRenderer == osgRenderer;
    const bool versionSupported = !requireQuick33 || (!context->isOpenGLES() &&
        QVersionNumber::fromString(QString::fromLatin1(qtVersion)) >= QVersionNumber(3,3) &&
        QVersionNumber::fromString(QString::fromLatin1(osgVersion)) >= QVersionNumber(3,3));
    if(!sameImplementation || !versionSupported)
    {
        std::cerr << "FAIL: " << scope << " requires matching current Qt and OSG GL implementations"
                  << (requireQuick33 ? " and desktop GL 3.3+" : "") << std::endl;
        return false;
    }
    return true;
}

// A private seam removes the pending size only; all failures, scheduling and
// recovery still pass through the production renderer and GUI retry entry.
struct QtQuickRetryTestAccess
{
    static void MissingSize(QQuickFramebufferObject::Renderer* base)
    {
        auto renderer = static_cast<QtOsgRenderer*>(base);
        if(!renderer) return;
        renderer->m_size = QSize();
        renderer->m_bPrepared = false;
        std::lock_guard<std::mutex> lock(renderer->m_binding->mutex);
        renderer->m_binding->ready = false;
        renderer->m_binding->guiReady = false;
    }
    static void RestoreSize(QQuickFramebufferObject::Renderer* base)
    {
        if(base) static_cast<QtOsgRenderer*>(base)->m_size = QSize(96,96);
    }
    static unsigned Count(QtOsgItem* item) { return item->m_retryCount; }
    static bool Pending(QtOsgItem* item)
        { return item->m_binding && item->m_binding->retryPending.load() != 0; }
    static bool Refreshing(QtOsgItem* item) { return item->m_pTimer->isActive(); }
};

namespace
{
bool RequireQuick(bool condition,const char* message)
{
    if(!condition) std::cerr << "FAIL: Quick lifecycle: " << message << std::endl;
    return condition;
}

void DrainQuickEvents()
{
    QCoreApplication::sendPostedEvents(nullptr,QEvent::MetaCall);
    QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
    QCoreApplication::processEvents();
}

// RenderControl supplies the real Qt Quick scene graph without exposing a native window.
// Only public QtOsgItem/Renderer APIs are used; the DLL owns its renderer and scene RTTI.
class QuickOffscreen
{
    std::unique_ptr<QQuickRenderControl> control;
    std::unique_ptr<QQuickWindow> window;
public:
    class Item : public QtOsgItem
    {
    public:
        using QtOsgItem::QtOsgItem;
        Renderer* createRenderer() const override
        {
            renderer = QtOsgItem::createRenderer();
            return renderer;
        }
        mutable Renderer* renderer{};
    };
    QuickOffscreen():control(std::make_unique<QQuickRenderControl>()),
        window(std::make_unique<QQuickWindow>(control.get())),
        item(std::make_unique<Item>(window->contentItem()))
    {
        window->setGeometry(0,0,96,96);
        window->setColor(Qt::black);
        item->setSize(QSizeF(96,96));
        item->setFrameRate(30);
        item->setType(QtOsgItem::Item_User);
        ObserveRequests();
    }
    ~QuickOffscreen()
    {
        Invalidate();
        item.reset();
        window.reset();
        control.reset();
        DrainQuickEvents();
    }
    bool Initialize(QOpenGLContext& next,QOffscreenSurface& nextSurface,const char* nextStage = "initial")
    {
        if(context && context != &next)
        {
            // invalidate() preserves QRhi. A genuinely different context needs
            // a new control/window, while the original item and scene survive.
            Invalidate();
            if(item)
            {
                item->setParentItem(nullptr);
                item->setParent(nullptr);
            }
            window.reset();
            control.reset();
            control = std::make_unique<QQuickRenderControl>();
            window = std::make_unique<QQuickWindow>(control.get());
            ObserveRequests();
            window->setGeometry(0,0,96,96);
            window->setColor(Qt::black);
            if(item)
            {
                item->setParent(window->contentItem());
                item->setParentItem(window->contentItem());
            }
        }
        context = &next;
        surface = &nextSurface;
        stage = nextStage;
        bindingChecked = false;
        bindingValid = true;
        if(!context->makeCurrent(surface)) return false;
        std::cout << "NodeFrame Quick stage=" << stage << " control=" << control.get()
                  << " window=" << window.get() << " requestedContext=" << context
                  << " shareGroup=" << context->shareGroup() << std::endl;
#if QT_VERSION >= QT_VERSION_CHECK(6,0,0)
        window->setGraphicsDevice(QQuickGraphicsDevice::fromOpenGLContext(context));
        if(!control->initialize()) return false;
#else
        control->initialize(context);
#endif
        initialized = true;
        target = std::make_unique<QOpenGLFramebufferObject>(QSize(96,96));
        if(!target->isValid()) return false;
#if QT_VERSION >= QT_VERSION_CHECK(6,0,0)
        window->setRenderTarget(QQuickRenderTarget::fromOpenGLTexture(target->texture(),target->size()));
#else
        window->setRenderTarget(target.get());
#endif
        if(item) item->update();
        return true;
    }
    void Invalidate()
    {
        if(!context) return;
        context->makeCurrent(surface);
        if(initialized) control->invalidate();
        initialized = false;
        target.reset();
    }
    QImage Frame(bool request = true)
    {
        if(!initialized || !context->makeCurrent(surface)) return {};
        if(item && request) item->update();
        frameRequested = false;
        control->polishItems();
#if QT_VERSION >= QT_VERSION_CHECK(6,0,0)
        control->beginFrame();
#endif
        control->sync();
        if(missingSize && item) QtQuickRetryTestAccess::MissingSize(item->renderer);
        if(!bindingChecked)
        {
#if QT_VERSION >= QT_VERSION_CHECK(6,0,0)
            auto actual = static_cast<QOpenGLContext*>(window->rendererInterface()->getResource(
                window.get(),QSGRendererInterface::OpenGLContextResource));
#else
            auto actual = window->openglContext();
#endif
            const auto version = reinterpret_cast<const char*>(::glGetString(GL_VERSION));
            std::cout << "NodeFrame Quick stage=" << stage << " QRhiContext=" << actual
                      << " QtCurrent=" << QOpenGLContext::currentContext()
                      << " requestedContext=" << context << " nativeGL="
                      << (version ? version : "<no current context>") << std::endl;
            bindingValid = RequireQuick(actual == context,
                "actual Qt Quick graphics context must equal the requested replacement context");
            bindingChecked = true;
        }
        if(bindingValid) control->render();
#if QT_VERSION >= QT_VERSION_CHECK(6,0,0)
        control->endFrame();
#endif
        if(!bindingValid || !context->makeCurrent(surface)) return {};
        return target->toImage();
    }
    bool Draw(const QColor& expected,const QString& imagePath = {})
    {
        QElapsedTimer deadline;
        deadline.start();
        QColor lastPixel;
        while(deadline.elapsed() < 10000)
        {
            DrainQuickEvents();
            const QImage image = Frame();
            if(!image.isNull())
            {
                const QColor pixel = image.pixelColor(image.width()/4,image.height()/4);
                lastPixel = pixel;
                if(std::abs(pixel.red()-expected.red()) <= 8 &&
                   std::abs(pixel.green()-expected.green()) <= 8 &&
                   std::abs(pixel.blue()-expected.blue()) <= 8 && pixel.alpha() > 240)
                    return imagePath.isEmpty() || image.save(imagePath);
            }
            if(!bindingValid) return false;
            QThread::msleep(5);
        }
        std::cerr << "Quick output timeout stage=" << stage << " context=" << context
                  << " actualPixel=" << (lastPixel.isValid() ? lastPixel.name(QColor::HexArgb).toStdString() : "<no image>")
                  << " expectedPixel=" << expected.name(QColor::HexArgb).toStdString() << std::endl;
        return RequireQuick(false,"real Qt Quick output did not contain the scene's requested background color");
    }
    std::unique_ptr<Item> item;
    bool missingSize{false};
    bool frameRequested{false};
private:
    void ObserveRequests()
    {
        QObject::connect(control.get(),&QQuickRenderControl::sceneChanged,control.get(),
            [this]() { frameRequested = true; });
        QObject::connect(control.get(),&QQuickRenderControl::renderRequested,control.get(),
            [this]() { frameRequested = true; });
    }
    QOpenGLContext* context{};
    QOffscreenSurface* surface{};
    std::unique_ptr<QOpenGLFramebufferObject> target;
    bool initialized{false};
    bool bindingChecked{false};
    bool bindingValid{true};
    const char* stage{"initial"};
};

struct QuickCoreCleanup
{
    ~QuickCoreCleanup() { DrainQuickEvents(); CloseSceneCore(); DrainQuickEvents(); }
};

bool TestControlledRendererOrder(ISceneGraphManager* manager)
{
    auto item = std::make_unique<QtOsgItem>();
    item->setType(QtOsgItem::Item_User);
    auto scene = manager->FindSceneGraph(item.get());
    if(!RequireQuick(scene != nullptr,"controlled renderer item must own a real scene")) return false;
    auto lifetime = scene->GetRoot()->AsOsgSceneNode()->GetLifetime();
    // Qt 6.11 makes Renderer::~Renderer protected; QObject supplies the real
    // renderer's public virtual destruction path on its creating thread.
    const auto create = [&] {
        return std::unique_ptr<QObject>(dynamic_cast<QObject*>(item->createRenderer()));
    };
    auto first = create();
    auto second = create();
    if(!RequireQuick(first && second,"actual public renderer must also provide its QObject lifetime")) return false;
    first.reset();
    DrainQuickEvents();
    if(!RequireQuick(manager->FindSceneGraph(item.get()) == scene && !lifetime.expired(),
        "releasing one renderer must preserve the other renderer's original scene")) return false;
    second.reset();
    // Create a successor before delivery of the old renderer's queued release.
    auto successor = create();
    DrainQuickEvents();
    if(!RequireQuick(manager->FindSceneGraph(item.get()) == scene && !lifetime.expired(),
        "a delayed old renderer release must not delete its successor's scene")) return false;
    successor.reset();
    DrainQuickEvents();
    if(!RequireQuick(manager->FindSceneGraph(item.get()) == scene && !lifetime.expired(),
        "renderer-first destruction must leave the living item and business scene intact")) return false;
    auto last = create();
    item.reset();
    DrainQuickEvents();
    last.reset();
    DrainQuickEvents();
    if(!RequireQuick(lifetime.expired(),"item-first destruction followed by renderer release must reclaim its scene"))
        return false;
    auto explicitItem = std::make_unique<QtOsgItem>();
    explicitItem->setType(QtOsgItem::Item_User);
    auto explicitScene = manager->FindSceneGraph(explicitItem.get());
    if(!RequireQuick(explicitScene != nullptr,"create scene for explicit deletion with a living manual renderer"))
        return false;
    auto explicitLifetime = explicitScene->GetRoot()->AsOsgSceneNode()->GetLifetime();
    std::unique_ptr<QObject> explicitRenderer(dynamic_cast<QObject*>(explicitItem->createRenderer()));
    if(!RequireQuick(explicitRenderer && manager->DeleteSceneGraph(explicitScene) && !explicitScene &&
        explicitLifetime.expired() && !manager->FindSceneGraph(explicitItem.get()),
        "explicit deletion must invalidate item binding and root while its real renderer remains alive")) return false;
    explicitItem.reset();
    explicitRenderer.reset();
    DrainQuickEvents();
    if(!RequireQuick(explicitLifetime.expired(),
        "releasing item and renderer after explicit deletion must not reclaim the scene twice")) return false;
    auto reboundItem = std::make_unique<QtOsgItem>();
    reboundItem->setType(QtOsgItem::Item_User);
    auto reboundScene = manager->FindSceneGraph(reboundItem.get());
    if(!RequireQuick(reboundScene != nullptr,"create scene whose item binding will be transferred")) return false;
    auto reboundLifetime = reboundScene->GetRoot()->AsOsgSceneNode()->GetLifetime();
    std::unique_ptr<QObject> reboundRenderer(dynamic_cast<QObject*>(reboundItem->createRenderer()));
    QQuickItem replacement;
    reboundScene->SetQuickItem(&replacement);
    if(!RequireQuick(reboundRenderer && manager->FindSceneGraph(&replacement) == reboundScene &&
        !manager->FindSceneGraph(reboundItem.get()),"transfer actual Quick scene to another living ordinary item"))
        return false;
    reboundItem.reset();
    reboundRenderer.reset();
    DrainQuickEvents();
    if(!RequireQuick(manager->FindSceneGraph(&replacement) == reboundScene && !reboundLifetime.expired(),
        "old item and renderer release must preserve the scene transferred to a different item")) return false;
    return RequireQuick(manager->DeleteSceneGraph(reboundScene) && !reboundScene && reboundLifetime.expired() &&
        !manager->FindSceneGraph(&replacement),"explicitly reclaim the transferred scene and clear its replacement binding");
}

bool TestRetryQuickRendering(ISceneGraphManager* manager,QOpenGLContext& context,QOffscreenSurface& surface)
{
    QuickOffscreen retry;
    auto scene = manager->FindSceneGraph(retry.item.get());
    if(!RequireQuick(scene != nullptr,"create scene for bounded initialization retries")) return false;
    auto lifetime = scene->GetRoot()->AsOsgSceneNode()->GetLifetime();
    const QColor color(144,64,192);
    SceneColor background;
    background.fR = color.redF(); background.fG = color.greenF(); background.fB = color.blueF();
    scene->GetMainWindow()->GetMainViewPoint()->SetPortBackColor(background);
    if(!retry.Initialize(context,surface,"retry-recovery") || !retry.Draw(color)) return false;
    const auto drive = [&](unsigned count,bool exhausted)
    {
        QElapsedTimer deadline;
        deadline.start();
        while(deadline.elapsed() < 5000)
        {
            DrainQuickEvents();
            if(retry.frameRequested) retry.Frame(false);
            if(QtQuickRetryTestAccess::Count(retry.item.get()) >= count &&
               (!exhausted || !QtQuickRetryTestAccess::Pending(retry.item.get()))) return true;
            QThread::msleep(2);
        }
        return RequireQuick(false,"GUI timer must drive consecutive real preparation failures within its bounded delay");
    };
    retry.missingSize = true;
    retry.Frame();
    if(!drive(3,false) || !RequireQuick(!QtQuickRetryTestAccess::Refreshing(retry.item.get()),
        "failed preparation must stop the regular frame timer")) return false;
    retry.missingSize = false;
    QtQuickRetryTestAccess::RestoreSize(retry.item->renderer);
    // Do not manually request the recovery frame: the pending retry must wake it.
    QElapsedTimer recovery;
    recovery.start();
    while(recovery.elapsed() < 3000 && !QtQuickRetryTestAccess::Refreshing(retry.item.get()))
    {
        DrainQuickEvents();
        if(retry.frameRequested) retry.Frame(false);
        QThread::msleep(2);
    }
    if(!RequireQuick(QtQuickRetryTestAccess::Refreshing(retry.item.get()),
        "successful timer-driven preparation must restore regular refresh") || !retry.Draw(color)) return false;
    retry.missingSize = true;
    retry.Frame();
    if(!drive(6,true)) return false;
    retry.frameRequested = false;
    QElapsedTimer quiet;
    quiet.start();
    while(quiet.elapsed() < 150)
    {
        DrainQuickEvents();
        QThread::msleep(2);
    }
    if(!RequireQuick(!retry.frameRequested && QtQuickRetryTestAccess::Count(retry.item.get()) == 6 &&
        manager->FindSceneGraph(retry.item.get()) == scene && !lifetime.expired(),
        "six delayed retries must stop without spinning or losing the business scene")) return false;
    // A renderer replacement starts a fresh budget. Destroy it with a timer
    // pending, then deliver that old timer after the successor has recovered.
    retry.Invalidate();
    if(!retry.Initialize(context,surface,"retry-old-renderer")) return false;
    retry.Frame();
    // FBO allocation can overwrite the injected size on its first frame.
    retry.Frame();
    if(!drive(1,false) || !RequireQuick(QtQuickRetryTestAccess::Pending(retry.item.get()),
        "replacement renderer must have its own pending retry")) return false;
    retry.Invalidate();
    retry.missingSize = false;
    if(!retry.Initialize(context,surface,"retry-successor") || !retry.Draw(color)) return false;
    QElapsedTimer late;
    late.start();
    while(late.elapsed() < 100)
    {
        DrainQuickEvents();
        QThread::msleep(2);
    }
    if(!RequireQuick(QtQuickRetryTestAccess::Refreshing(retry.item.get()) &&
        !QtQuickRetryTestAccess::Pending(retry.item.get()),
        "late old retry must not stop or modify the recovered successor") || !retry.Draw(color)) return false;
    // Cancellation by scene unbinding and item destruction must also be safe.
    retry.missingSize = true;
    retry.Frame();
    if(!drive(1,false)) return false;
    if(!RequireQuick(manager->DeleteSceneGraph(scene) && !scene && lifetime.expired(),
        "unbind a scene with retry pending")) return false;
    retry.item.reset();
    DrainQuickEvents();
    retry.Invalidate();
    std::cout << "NodeFrame Quick retries: PASS" << std::endl;
    return true;
}

bool TestUnavailableQuickRendering(ISceneGraphManager* manager,QOpenGLContext& context,QOffscreenSurface& surface)
{
    QuickOffscreen unavailable;
    auto scene = manager->FindSceneGraph(unavailable.item.get());
    if(!RequireQuick(scene != nullptr,"create actual Quick item scene for the unavailable-OSG failure path"))
        return false;
    auto lifetime = scene->GetRoot()->AsOsgSceneNode()->GetLifetime();
    if(!unavailable.Initialize(context,surface,"unavailable-renderer"))
    {
        std::cerr << "Quick unavailable-renderer lifecycle not exercised: Qt Quick render control could not initialize"
                  << std::endl;
        return false;
    }
    QImage fallback;
    for(unsigned frame = 0; frame != 3; ++frame)
    {
        DrainQuickEvents();
        fallback = unavailable.Frame();
        if(!RequireQuick(!fallback.isNull(),"unready OSG renderer must safely return a real Qt Quick fallback frame"))
            return false;
    }
    unavailable.Invalidate();
    DrainQuickEvents();
    if(!RequireQuick(manager->FindSceneGraph(unavailable.item.get()) == scene && !lifetime.expired(),
        "releasing an unavailable renderer must preserve its living item's scene")) return false;
    unavailable.item.reset();
    DrainQuickEvents();
    if(!RequireQuick(lifetime.expired(),"destroying the unready item must reclaim its real scene")) return false;
    if(!RequireQuick(fallback.save(QDir::current().filePath("quick-unavailable.png")),
        "save the Qt Quick fallback frame in the private runtime")) return false;
    std::cout << "NodeFrame Quick unavailable-renderer lifecycle: PASS (3 Qt Quick fallback frames; OSG image unverified)"
              << std::endl;
    return true;
}
}

bool TestQuickLifecycle()
{
#if QT_VERSION >= QT_VERSION_CHECK(6,0,0)
    QQuickWindow::setGraphicsApi(QSGRendererInterface::OpenGL);
#endif
    const QString runtime = qEnvironmentVariable("NODEFRAME_MAP_RUNTIME");
    if(!RequireQuick(QDir::isAbsolutePath(runtime) && QDir::setCurrent(runtime),
        "Quick requires a private absolute runtime")) return false;
    QSurfaceFormat format;
    format.setVersion(3,3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    format.setDepthBufferSize(24);
    format.setStencilBufferSize(8);
    QOpenGLContext initial;
    initial.setFormat(format);
    if(!RequireQuick(initial.create(),"create initial Quick OpenGL context")) return false;
    QOffscreenSurface surface;
    surface.setFormat(initial.format());
    surface.create();
    if(!RequireQuick(surface.isValid() && initial.makeCurrent(&surface),"make initial Quick surface current"))
        return false;
    QByteArray virtualExe = QFile::encodeName(QDir::toNativeSeparators(runtime + "/NodeFrameQuick.exe"));
    char* checkedArguments[]{virtualExe.data(),nullptr};
    if(!RequireQuick(CheckPC(checkedArguments) && GetSceneCore(),"initialize actual SceneCored core through CheckPC"))
        return false;
    QuickCoreCleanup cleanup;
    auto manager = GetSceneCore()->GetSceneGraphManager();
    if(!TestControlledRendererOrder(manager)) return false;
    std::cout << "NodeFrame Quick ownership: PASS" << std::endl;
    // Qt can load opengl32sw while OSG's global GL entry points still use the
    // system opengl32. Detect that boundary before either engine draws.
    if(!RequireQuick(initial.makeCurrent(&surface),"restore initial Qt context for GL compatibility check"))
        return false;
    if(!CheckCurrentOpenGLCompatibility(true))
    {
        // Exercise the product's normal unready path; do not force OSG to draw
        // through mismatched GL entry points or report a full Quick success.
        TestUnavailableQuickRendering(manager,initial,surface);
        return false;
    }
    if(!TestRetryQuickRendering(manager,initial,surface)) return false;
    QOpenGLContext sharing,independent;
    sharing.setFormat(initial.format());
    sharing.setShareContext(&initial);
    independent.setFormat(initial.format());
    if(!RequireQuick(sharing.create() && independent.create() &&
        QOpenGLContext::areSharing(&initial,&sharing) && !QOpenGLContext::areSharing(&initial,&independent),
        "prepare genuine shared and non-shared Quick contexts")) return false;
    {
        QuickOffscreen first,peer;
        ISceneGraph* original = manager->FindSceneGraph(first.item.get());
        ISceneGraph* peerScene = manager->FindSceneGraph(peer.item.get());
        if(!RequireQuick(original && peerScene && original != peerScene,"create two actual Quick-owned scenes"))
            return false;
        auto point = dynamic_cast<IPoint*>(original->GetPlot()->CreateSceneNode("IPoint"));
        if(!RequireQuick(point != nullptr,"create a real plugin business node in the Quick scene")) return false;
        point->AsOsgSceneNode()->SetCanDelete(false);
        point->SetCanPick(true);
        point->AddPoint(0,ScenePos());
        point->SetPointSize(10);
        if(!RequireQuick(original->GetRoot()->AddSceneNode(point),"attach real business point to Quick scene")) return false;
        auto lifetime = point->AsOsgSceneNode()->GetLifetime();
        auto peerLifetime = peerScene->GetRoot()->AsOsgSceneNode()->GetLifetime();
        const QColor firstColor(32,192,64),peerColor(48,80,208);
        SceneColor background;
        background.fR = firstColor.redF(); background.fG = firstColor.greenF(); background.fB = firstColor.blueF();
        original->GetMainWindow()->GetMainViewPoint()->SetPortBackColor(background);
        background.fR = peerColor.redF(); background.fG = peerColor.greenF(); background.fB = peerColor.blueF();
        peerScene->GetMainWindow()->GetMainViewPoint()->SetPortBackColor(background);
        if(!RequireQuick(first.Initialize(initial,surface,"initial-scene") && peer.Initialize(initial,surface,"peer-scene"),
            "initialize actual offscreen Qt Quick render controls") ||
            !first.Draw(firstColor,runtime + "/quick-initial.png") || !peer.Draw(peerColor)) return false;
        const auto pickID = point->PickID();
        const auto alive = [&] {
            // Stop safely on the old implementation before touching its deleted scene or node.
            if(!RequireQuick(manager->FindSceneGraph(first.item.get()) == original && !lifetime.expired(),
                "living Quick item must preserve the original scene and business node after renderer release"))
                return false;
            return RequireQuick(pickID && point->GetCount() == 1 && original->GetPlot()->FindNodeByID(pickID) == point &&
                manager->FindSceneGraph(peer.item.get()) == peerScene && !peerLifetime.expired(),
                "renderer replacement must preserve original business identity and independent peer scene");
        };
        // Deliver the old renderer's deferred release while its item remains alive.
        first.Invalidate();
        DrainQuickEvents();
        if(!alive()) return false;
        if(!RequireQuick(first.Initialize(initial,surface,"same-context"),"recreate renderer in the same Qt context") ||
            !first.Draw(firstColor,runtime + "/quick-same-context.png") || !alive()) return false;
        first.Invalidate();
        DrainQuickEvents();
        if(!alive() || !RequireQuick(first.Initialize(sharing,surface,"shared-context"),"recreate renderer in a shared Qt context") ||
            !first.Draw(firstColor,runtime + "/quick-shared-context.png") || !peer.Draw(peerColor) || !alive()) return false;
        first.Invalidate();
        DrainQuickEvents();
        if(!alive() || !RequireQuick(first.Initialize(independent,surface,"independent-context"),"recreate renderer in a non-shared Qt context") ||
            !first.Draw(firstColor,runtime + "/quick-independent-context.png") ||
            !peer.Draw(peerColor,runtime + "/quick-peer.png") || !alive()) return false;
        if(!RequireQuick(manager->DeleteSceneGraph(original) && !original && lifetime.expired() &&
            !manager->FindSceneGraph(first.item.get()),"explicitly delete scene while item and actual renderer remain alive"))
            return false;
        first.Frame();
        first.Invalidate();
        DrainQuickEvents();
        if(!peer.Draw(peerColor) || !RequireQuick(manager->FindSceneGraph(peer.item.get()) == peerScene,
            "explicit peer deletion must preserve another scene's real Quick output")) return false;
        // Destroy a real rendered item before its remaining scene-graph renderer.
        peer.item.reset();
        DrainQuickEvents();
        peer.Frame();
        peer.Invalidate();
        DrainQuickEvents();
        if(!RequireQuick(peerLifetime.expired(),"rendered item-first destruction must finally reclaim its scene"))
            return false;
    }
    DrainQuickEvents();
    std::cout << "NodeFrame Quick: PASS" << std::endl;
    return true;
}

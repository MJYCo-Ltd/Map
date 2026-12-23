#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <iomanip>
#include <memory>
#include <limits>
#include <set>
#include <vector>
#include <thread>

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEvent>
#include <QFile>
#include <QFileInfo>
#include <QLibrary>
#include <QMetaObject>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QOpenGLFramebufferObject>
#include <QOpenGLFunctions>
#include <QQuickItem>
#include <QSemaphore>
#include <QTemporaryDir>
#include <QThread>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

#include <osg/Matrix>
#include <osg/Geometry>
#include <osg/Camera>
#include <osg/StateSet>
#include <osg/Uniform>
#include <osg/LightSource>
#include <osg/NodeVisitor>
#include <osg/LOD>
#include <osg/Geode>
#include <osg/PrimitiveSet>
#include <osg/observer_ptr>
#include <osgEarth/Map>
#include <osgEarth/EarthManipulator>
#include <osgEarth/Horizon>
#include <osgEarth/MapNode>
#include <osgEarth/Terrain>
#include <osgEarth/TerrainEngineNode>
#include <osgEarth/Profile>
#include <osgEarth/Threading>
#include <osgEarth/VisibleLayer>
#include <osgEarth/ModelLayer>
#include <osgGA/CameraManipulator>
#include <osgGA/NodeTrackerManipulator>
#include <osgGA/GUIEventAdapter>
#include <osgGA/GUIEventHandler>
#include <osgViewer/View>
#include <Inner/IOsgSceneNode.h>
#include <Inner/ImplMapSceneNode.hpp>
#include <Inner/IOsgViewPoint.h>
#include <Inner/OsgExtern/IOsgMapSceneNode.h>
#include <SceneGraph/IWindow.h>
#include <SceneGraph/IViewPort.h>
#include <Plot/IPlot.h>
#include <Plot/Common/ISceneVisualGroup.h>
#include <Plot/Map/IMap.h>
#include <Plot/Map/IMapLayer.h>
#include <Plot/Map/IMapLocation.h>
#include <Plot/Map/IMapPoint.h>
#include <Plot/Map/IMapLine.h>
#include <Plot/Map/IMapPolygon.h>
#include <Plot/Map/IMapPolygon3D.h>
#include <Plot/Map/IMapCoverImage.h>
#include <Plot/SceneShape/ILabel.h>
#include <Plot/SceneShape/IImage.h>
#include <Plot/SpaceBackGround/Solar/PlanetModel.h>
#include <ExternShape/MapArc.h>
#include <ExternShape/MapCircle.h>
#include <ExternShape/MapExternLine.h>
#include <ExternShape/MapPlaceNode.h>
#include <ExternShape/MapRectange.h>
#include "LoadQmlMap/PlotMap.h"
#include "LoadMap/CSimpleLabel.h"
#include <Plot/Map/IMapObserver.h>
#include <Plot/SatelliteShow/ISatellite.h>
#include <Plot/SceneShape/ILine.h>
#include <Satellite/SGP4.h>
#include <Tool/ITool.h>
#include "SceneCore/SceneGraph/SceneGraphManager.h"
#include "SceneCore/SceneGraph/QtSceneGraph.h"
#include "SceneCore/SceneGraph/QtRender.h"
#include "SceneCore/SceneGraph/MyEarthManipulator.h"
#include "SceneCore/Window/QtWindow.h"
#include "SceneCore/Window/QtFBOWindow.h"
#include "PixelView.hpp"

extern void InitSolarName();

namespace
{
void MapTimeout(const char* operation)
{
    std::cerr << "FAIL: map switching timeout: " << operation << std::endl;
    std::_Exit(EXIT_FAILURE);
}

void WaitMap(QSemaphore& completed,const char* operation)
{
    if(!completed.tryAcquire(1,15000))
    {
        MapTimeout(operation);
    }
}

class MapDirectory
{
public:
    MapDirectory():original(QDir::currentPath()){}
    ~MapDirectory()
    {
        if(!QDir::setCurrent(original))
        {
            std::cerr << "FAIL: restore map test working directory" << std::endl;
            std::_Exit(EXIT_FAILURE);
        }
    }

private:
    QString original;
};

// 连接和信号量均活到最后一帧返回之后，不遗留引用栈对象的回调。
class MapFrames
{
public:
    ~MapFrames()
    {
        QObject::disconnect(connection);
    }

    bool Init(ISceneGraph* scene,QOpenGLContext& shared)
    {
        auto graph = dynamic_cast<QtSceneGraph*>(scene);
        render = scene ? dynamic_cast<QtRender*>(scene->SceneGraphRender()) : nullptr;
        auto window = scene ? dynamic_cast<QtWindow*>(scene->GetMainWindow()) : nullptr;
        if(!graph || !render || !window || !graph->GetRenderThread())
        {
            return false;
        }
        thread = graph->GetRenderThread();
        fbo = window->GetOsgWindow();
        if(!fbo)
        {
            return false;
        }
        scene->Run();
        QSemaphore started;
        if(!QMetaObject::invokeMethod(render,[this,&started] {
            render->UpdateRender();
            started.release();
        },Qt::QueuedConnection))
        {
            return false;
        }
        WaitMap(started,"startup barrier");
        fbo->InitSurface(thread);
        if(!fbo->InitContext(&shared) || !fbo->IsInit())
        {
            return false;
        }
        connection = QObject::connect(render,&QtRender::RenderAFrame,render,[this] {
            correctThread = correctThread && QThread::currentThread() == thread;
            completed.release();
        },Qt::DirectConnection);
        return Frame();
    }

    bool Frame()
    {
        if(!render || !connection)
        {
            return false;
        }
        QCoreApplication::postEvent(render,
            new QEvent(static_cast<QEvent::Type>(RENDER_START)));
        WaitMap(completed,"real viewer.frame");
        // 信号来自 Render 内部，额外屏障保证整个事件处理已经返回。
        QSemaphore returned;
        if(!QMetaObject::invokeMethod(render,[&returned] {
            returned.release();
        },Qt::QueuedConnection))
        {
            return false;
        }
        WaitMap(returned,"frame return barrier");
        return correctThread;
    }

    bool Settle()
    {
        // 下一帧执行本帧回调提交的 OSG 节点操作。
        return Frame() && Frame();
    }

private:
    QtRender* render{};
    QThread* thread{};
    osg::ref_ptr<QtFBOWindow> fbo;
    QSemaphore completed;
    QMetaObject::Connection connection;
    bool correctThread{true};
};

class FindPlanetLod final:public osg::NodeVisitor
{
public:
    FindPlanetLod():osg::NodeVisitor(TRAVERSE_ALL_CHILDREN) {}
    void apply(osg::LOD& node) override
    {
        if(!lod) lod = &node;
        traverse(node);
    }
    osg::observer_ptr<osg::LOD> lod;
};

class FindPlanetGeometry final:public osg::NodeVisitor
{
public:
    FindPlanetGeometry():osg::NodeVisitor(TRAVERSE_ALL_CHILDREN) {}
    void apply(osg::Geometry& node) override
    {
        if(!geometry) geometry = &node;
        traverse(node);
    }
    void apply(osg::Geode& node) override
    {
        for(unsigned index = 0; index < node.getNumDrawables(); ++index)
        {
            geometry = dynamic_cast<osg::Geometry*>(node.getDrawable(index));
            if(geometry) return;
        }
        traverse(node);
    }
    osg::ref_ptr<osg::Geometry> geometry;
};

bool TestPlanetLodPixels(QOpenGLContext& shared,QOffscreenSurface& surface)
{
    bool passed = true;
    const auto check = [&passed](bool value,const std::string& message) {
        if(!value) { passed = false; std::cerr << "FAIL: " << message << std::endl; }
        return value;
    };
    CSceneGraphManager manager;
    ISceneGraph* scene = manager.CreateSceneGraph(ISceneGraph::SCENEGRAPH_USER);
    MapFrames frames;
    if(!check(scene && frames.Init(scene,shared),
        "initialize real scene frame updates for planetary LOD pixel regression")) return false;

    if(!check(shared.makeCurrent(&surface),
        "make shared Qt context current for planetary pixel view")) return false;
    PixelView pixels(128,128);
    if(!check(pixels.valid(),"create planetary pixel view in current Qt context")) return false;
    struct PixelResult
    {
        size_t count{0};
        GLenum error{GL_NO_ERROR};
        float minimumDepth{1.0f};
    };
    const auto hasDrawnPixels = [&pixels] {
        pixels.render();
        std::vector<unsigned char> rgba(128u * 128u * 4u);
        auto functions = QOpenGLContext::currentContext()->functions();
        functions->glFinish();
        functions->glReadPixels(0,0,128,128,GL_RGBA,GL_UNSIGNED_BYTE,rgba.data());
        size_t drawn = 0;
        for(size_t index = 0; index < rgba.size(); index += 4)
            if(rgba[index] > 8 || rgba[index+1] > 8 || rgba[index+2] > 8) ++drawn;
        std::vector<float> depths(128u * 128u,1.0f);
        functions->glReadPixels(0,0,128,128,GL_DEPTH_COMPONENT,GL_FLOAT,depths.data());
        const float minimumDepth = *std::min_element(depths.begin(),depths.end());
        return PixelResult{drawn,functions->glGetError(),minimumDepth};
    };
    pixels.camera()->setProjectionMatrixAsPerspective(45.0,1.0,1.0e5,1.0e10);
    InitSolarName();

    const auto checkPlanet = [&](osg::Node* node,const char* name,double farDistance,
                                 double nearDistance,bool rotateAtFar) {
        FindPlanetLod lodFinder;
        node->accept(lodFinder);
        if(!check(lodFinder.lod.valid() && lodFinder.lod->getNumChildren() == 2,
            std::string(name) + " must expose sphere and screen point LOD children")) return false;
        FindPlanetGeometry pointFinder;
        lodFinder.lod->getChild(1)->accept(pointFinder);
        auto vertices = pointFinder.geometry.valid() ?
            dynamic_cast<osg::Vec3Array*>(pointFinder.geometry->getVertexArray()) : nullptr;
        if(!check(vertices && vertices->size() == 1 &&
            vertices->front() == osg::Vec3(0,0,0),
            std::string(name) + " point must contain exactly one local-origin vertex")) return false;

        pixels.camera()->setViewMatrixAsLookAt(osg::Vec3d(0,0,farDistance),
            osg::Vec3d(0,0,0),osg::Vec3d(0,1,0));
        const PixelResult farPixels = hasDrawnPixels();
        pixels.camera()->setViewMatrixAsLookAt(osg::Vec3d(0,0,nearDistance),
            osg::Vec3d(0,0,0),osg::Vec3d(0,1,0));
        const PixelResult nearPixels = hasDrawnPixels();
        if(!check(farPixels.count > 0 && nearPixels.count > farPixels.count &&
            farPixels.error == GL_NO_ERROR && nearPixels.error == GL_NO_ERROR &&
            farPixels.minimumDepth >= 1.0f - 1.0e-6f &&
            nearPixels.minimumDepth >= 1.0f - 1.0e-6f,
            std::string(name) + " must draw across point and sphere LODs without GL errors or depth writes"))
        {
            std::cerr << "planet LOD pixels " << name << " far=" << farPixels.count
                      << " near=" << nearPixels.count << " gl=0x" << std::hex
                      << farPixels.error << "/0x" << nearPixels.error << std::dec
                      << " minDepth=" << farPixels.minimumDepth << '/' << nearPixels.minimumDepth
                      << std::endl;
            return false;
        }
        if(rotateAtFar)
        {
            pixels.camera()->setViewMatrixAsLookAt(osg::Vec3d(farDistance,0,0),
                osg::Vec3d(0,0,0),osg::Vec3d(0,0,1));
            const PixelResult rotated = hasDrawnPixels();
            if(!check(rotated.count > 0 && rotated.error == GL_NO_ERROR &&
                rotated.minimumDepth >= 1.0f - 1.0e-6f,
                std::string(name) + " point LOD must stay visible after view rotation without GL errors or depth writes"))
            {
                std::cerr << "planet LOD pixels " << name << " rotated=" << rotated.count
                          << " gl=0x" << std::hex << rotated.error << std::dec
                          << " minDepth=" << rotated.minimumDepth << std::endl;
                return false;
            }
        }
        return true;
    };

    CPlanetModel moon(scene,9);
    osg::Node* moonNode = moon.GetNode();
    if(!check(moonNode && pixels.root->addChild(moonNode) && frames.Settle(),
        "attach real moon and commit factory frame updates") ||
        !checkPlanet(moonNode,"moon",1.0e8,1.0e7,true)) return false;
    pixels.root->removeChild(moonNode);
    CPlanetModel jupiter(scene,4);
    osg::Node* jupiterNode = jupiter.GetNode();
    if(!check(jupiterNode && pixels.root->addChild(jupiterNode) && frames.Settle(),
        "attach real Jupiter and commit factory frame updates") ||
        !checkPlanet(jupiterNode,"Jupiter",2.0e9,3.5e8,false)) return false;
    return passed;
}

bool TestSatelliteOrbitPixels(QOpenGLContext& shared,QOffscreenSurface& surface)
{
    bool passed=true;
    const auto check=[&](bool value,const char* message) {
        if(!value) { passed=false; std::cerr << "FAIL: " << message << std::endl; }
        return value;
    };
    CSceneGraphManager manager;
    auto scene=manager.CreateSceneGraph(ISceneGraph::SCENEGRAPH_3D);
    auto satellite=scene ? dynamic_cast<ISatellite*>(scene->GetPlot()->CreateSceneNode("ISatellite")) : nullptr;
    MapFrames frames;
    // The factory/MapFrames own updates, while only PixelView traverses this satellite's shaders.
    // Existing map lifecycle tests below separately exercise satellites attached to the real map.
    if(!check(satellite && frames.Init(scene,shared),
        "initialize real satellite factory and map frames for orbit pixels")) return false;
    satellite->SetOribitWidth(3);
    satellite->SetOribitColor(SceneColor(1,1,1,1));
    if(!check(frames.Settle(),"commit satellite orbit style")) return false;
    // The satellite's ordinary model group is child 0; its real ILine program node is child 1.
    auto group=satellite->AsOsgSceneNode()->GetOsgNode()->asGroup();
    if(!check(group && group->getNumChildren() == 2,"satellite must retain its model and ILine children")) return false;
    osg::ref_ptr<osg::Node> orbitNode=group->getChild(1);
    FindPlanetGeometry finder;
    orbitNode->accept(finder);
    auto geometry=finder.geometry;
    if(!check(geometry && geometry->getNumPrimitiveSets() == 1 &&
        geometry->getPrimitiveSet(0)->getMode() == GL_LINE_STRIP,
        "satellite orbit must use the actual ILine line-strip geometry")) return false;
    if(!check(shared.makeCurrent(&surface),"make orbit pixel context current")) return false;
    PixelView pixels(512,512);
    if(!check(pixels.valid(),"create orbit pixel FBO")) return false;
    pixels.root->addChild(orbitNode);
    auto gl=shared.functions();
    const auto vertices=[&] { return dynamic_cast<osg::Vec3Array*>(geometry->getVertexArray()); };
    const auto render=[&] {
        pixels.render();
        std::vector<unsigned char> rgba(512u*512u*4u);
        gl->glReadPixels(0,0,512,512,GL_RGBA,GL_UNSIGNED_BYTE,rgba.data());
        check(gl->glGetError() == GL_NO_ERROR,"satellite orbit FBO must render without GL errors");
        return rgba;
    };
    const auto submit=[&](const std::vector<double>& times,const std::vector<Math::CVector>& pv) {
        satellite->SetJ2000Oribit(times,pv);
        return check(frames.Settle(),"commit real satellite orbit vertices");
    };
    // Analytic circular input isolates width from actual nodal precession and front/back crossings.
    const double epoch=60000.0,radius=7200000.0,period=6130.0;
    const double omega=2.0*osg::PI/period;
    const auto circle=[&](double seconds) {
        const double a=omega*seconds;
        return Math::CVector(radius*std::cos(a),radius*std::sin(a),0,
            -radius*omega*std::sin(a),radius*omega*std::cos(a),0);
    };
    std::vector<double> times;
    std::vector<Math::CVector> pv;
    const auto checkCirclePixels=[&](const char* label) {
        for(double extent : {9.0e6,1.3e7})
        {
            pixels.camera()->setProjectionMatrixAsOrtho(-extent,extent,-extent,extent,1.0e5,1.0e8);
            pixels.camera()->setViewMatrixAsLookAt(osg::Vec3d(1.0e7,-1.4e7,2.6e7),
                osg::Vec3d(),osg::Vec3d(0,0,1));
            const auto rgba=render();
            const auto matrix=pixels.camera()->getViewMatrix()*pixels.camera()->getProjectionMatrix()*
                pixels.camera()->getViewport()->computeWindowMatrix();
            double smallest=1000,largest=0;
            for(int sample=0;sample<20;++sample)
            {
                const double seconds=(sample+.5)*300;
                const auto p=circle(seconds),q=circle(seconds+1);
                const osg::Vec3d center=osg::Vec3d(p(0),p(1),p(2))*matrix;
                const osg::Vec3d ahead=osg::Vec3d(q(0),q(1),q(2))*matrix;
                osg::Vec2d tangent(ahead.x()-center.x(),ahead.y()-center.y());
                tangent.normalize();
                const osg::Vec2d normal(-tangent.y(),tangent.x());
                unsigned lit=0;
                for(int y=std::max(0,int(center.y())-16);y<std::min(512,int(center.y())+17);++y)
                    for(int x=std::max(0,int(center.x())-16);x<std::min(512,int(center.x())+17);++x)
                    {
                        const osg::Vec2d delta(x+.5-center.x(),y+.5-center.y());
                        if(std::abs(delta*tangent) < 6 && std::abs(delta*normal) < 10 &&
                           rgba[(static_cast<size_t>(y)*512+x)*4] > 127) ++lit;
                    }
                const double width=lit/12.0;
                smallest=std::min(smallest,width); largest=std::max(largest,width);
            }
            std::cout << "Orbit pixels: " << label << "; extent=" << extent << "; width="
                      << smallest << ".." << largest << "px" << std::endl;
            if(!check(smallest >= 2.25 && largest <= 3.75,label))
                std::cerr << "orbit normal-section widths: " << smallest << ".." << largest
                          << "px, extent=" << extent << std::endl;
        }
    };
    for(unsigned count : {22u,288u})
    {
        times.clear(); pv.clear();
        for(unsigned i=0;i<count;++i) { times.push_back(epoch+i*300.0/86400.0); pv.push_back(circle(i*300.0)); }
        if(!submit(times,pv)) return false;
        checkCirclePixels(count == 22 ? "single orbit must retain a 3px curved contour" :
            "full-day overlapping orbits must retain a 3px curved contour at every phase");
    }
    satellite->UpdateJ2000OribitShow(0,6000);
    if(!check(frames.Settle(),"commit time-window circular orbit")) return false;
    checkCirclePixels("time-window orbit must use the same curved 3px contour");

    Satellite::CSGP4 sgp4("1 24792U 97020A 15295.80870870 .00000395 00000-0 13414-3 0  9995",
        "2 24792 86.4009 210.8757 0002055 81.6361 278.5068 14.34222478966712");
    if(!check(bool(sgp4),"load the actual LoadMap satellite 24792 TLE")) return false;
    const double tleEpoch=sgp4.GetTLEEpoch();
    times.clear(); pv.clear();
    for(int seconds=0;seconds<86400;seconds+=300)
    {
        times.push_back(tleEpoch+seconds/86400.0);
        pv.push_back(sgp4.CalPV(times.back()));
        if(!check(pv.back().Size() == 6,"SGP4 sample must contain position and velocity")) return false;
    }
    // Compare independent SGP4 quarter-interval samples to the actual rendered polyline.
    const auto checkSamples=[&](const std::vector<double>& sampleTimes,
                               const std::vector<Math::CVector>& samples,size_t first,size_t last) {
        const auto line=vertices();
        if(!check(line && !line->empty(),"satellite must publish actual orbit vertices")) return;
        size_t begin=0;
        double largest=0;
        bool originals=true;
        for(size_t i=first;i<=last;++i)
        {
            const osg::Vec3 endpoint(samples[i](0),samples[i](1),samples[i](2));
            size_t end=begin;
            while(end<line->size() && line->at(end) != endpoint) ++end;
            if(end == line->size()) { originals=false; break; }
            if(i>first)
                for(double fraction : {.25,.5,.75})
                {
                    const auto reference=sgp4.CalPV(sampleTimes[i-1]+(sampleTimes[i]-sampleTimes[i-1])*fraction);
                    const osg::Vec3d point(reference(0),reference(1),reference(2));
                    double nearest=1.0e100;
                    for(size_t j=begin;j<end;++j)
                    {
                        const osg::Vec3d a=line->at(j),delta=osg::Vec3d(line->at(j+1))-a;
                        const double length=delta.length2();
                        const double t=length>0 ? std::clamp((point-a)*delta/length,0.0,1.0) : 0;
                        nearest=std::min(nearest,(point-(a+delta*t)).length());
                    }
                    largest=std::max(largest,nearest);
                }
            begin=end;
        }
        check(originals && line->front() == osg::Vec3(samples[first](0),samples[first](1),samples[first](2)) &&
            line->back() == osg::Vec3(samples[last](0),samples[last](1),samples[last](2)),
            "curved orbit must preserve every original sample and the complete selected range in order");
        std::cout << "SGP4 centerline: samples=" << sampleTimes.size() << " selected=" << first
                  << ".." << last << " maximumError=" << largest << "m" << std::endl;
        if(!check(largest < 1000,"actual SGP4 orbit centerline must stay within 1km of dense reference samples"))
            std::cerr << "SGP4 maximum centerline error: " << largest << "m" << std::endl;
    };
    if(!submit(times,pv)) return false;
    checkSamples(times,pv,0,pv.size()-1);
    auto referenceLine=dynamic_cast<ILine*>(scene->GetPlot()->CreateSceneNode("ILine"));
    if(!check(referenceLine != nullptr,"create real reference ILine")) return false;
    referenceLine->SetLineWidth(3); referenceLine->SetColor(SceneColor(1,1,1,1));
    std::vector<ScenePos> dense;
    for(int seconds=0;seconds<=86100;seconds+=15)
    {
        const auto value=sgp4.CalPV(tleEpoch+seconds/86400.0);
        dense.push_back(ScenePos{value(0),value(1),value(2)});
    }
    referenceLine->SetMultPos(dense);
    if(!check(frames.Settle(),"commit independent dense SGP4 reference ILine")) return false;
    const osg::Vec3d start(pv[0](0),pv[0](1),pv[0](2)),velocity(pv[0](3),pv[0](4),pv[0](5));
    osg::Vec3d normal=start^velocity; normal.normalize();
    osg::Vec3d radial=start; radial.normalize();
    pixels.camera()->setViewMatrixAsLookAt((normal*2.6+radial*1.2)*1.0e7,osg::Vec3d(),normal^radial);
    pixels.camera()->setProjectionMatrixAsOrtho(-9.0e6,9.0e6,-9.0e6,9.0e6,1.0e5,1.0e8);
    const auto actual=render();
    pixels.root->removeChild(orbitNode);
    pixels.root->addChild(referenceLine->AsOsgSceneNode()->GetRealNode());
    const auto reference=render();
    unsigned mismatched=0,lit=0;
    for(const auto& pair : {std::make_pair(&actual,&reference),std::make_pair(&reference,&actual)})
        for(int y=1;y<511;++y)
            for(int x=1;x<511;++x)
                if((*pair.first)[(static_cast<size_t>(y)*512+x)*4] > 127)
                {
                    ++lit;
                    bool found=false;
                    for(int dy=-1;dy<=1;++dy) for(int dx=-1;dx<=1;++dx)
                        found |= (*pair.second)[(static_cast<size_t>(y+dy)*512+x+dx)*4] > 127;
                    if(!found) ++mismatched;
                }
    std::cout << "SGP4 contour: unmatched=" << mismatched << '/' << lit << " pixels" << std::endl;
    if(!check(lit > 1000 && mismatched <= std::max(8u,lit/100),
        "full-day actual SGP4 orbit pixels must follow the dense reference contour within one pixel"))
        std::cerr << "SGP4 contour unmatched=" << mismatched << '/' << lit << std::endl;
    pixels.root->removeChild(referenceLine->AsOsgSceneNode()->GetRealNode());
    pixels.root->addChild(orbitNode);
    satellite->UpdateJ2000OribitShow(599.5,600);
    if(!check(frames.Settle(),"commit actual SGP4 display window")) return false;
    checkSamples(times,pv,2,4); // Existing range selection includes the first sample beyond its end.
    std::vector<double> irregularTimes;
    std::vector<Math::CVector> irregularPV;
    for(double seconds : {0.,80.,230.,500.,620.,910.,1080.})
    {
        irregularTimes.push_back(tleEpoch+seconds/86400.0);
        irregularPV.push_back(sgp4.CalPV(irregularTimes.back()));
    }
    if(!submit(irregularTimes,irregularPV)) return false;
    checkSamples(irregularTimes,irregularPV,0,irregularPV.size()-1);
    const std::vector<Math::CVector> raw{circle(0),circle(300),circle(600)};
    for(const auto& invalidTimes : {
        std::vector<double>{epoch,epoch,epoch},
        std::vector<double>{epoch,epoch-300.0/86400,epoch-600.0/86400},
        std::vector<double>{epoch,std::numeric_limits<double>::quiet_NaN(),epoch+600.0/86400}})
    {
        if(!submit(invalidTimes,raw)) return false;
        check(vertices() && vertices()->size() == raw.size(),
            "nonincreasing or invalid times must retain raw segments without invented interpolated loops");
    }
    for(bool repeated : {false,true})
    {
        std::vector<Math::CVector> degenerate=raw;
        for(auto& value : degenerate)
            if(repeated) value=raw.front();
            else for(int component=3;component<6;++component) value(component)=0;
        if(!submit({epoch,epoch+300.0/86400,epoch+600.0/86400},degenerate)) return false;
        check(vertices() && vertices()->size() == degenerate.size(),
            "zero velocities and repeated positions must retain raw segments without spurious curvature");
    }
    if(!submit({epoch,epoch+300.0/86400},{raw[0],raw[1]})) return false;
    const size_t twoPointCount=vertices() ? vertices()->size() : 0;
    satellite->UpdateJ2000OribitShow(0,0);
    if(!check(frames.Settle(),"commit zero-duration two-point orbit")) return false;
    check(vertices() && vertices()->empty(),"zero display duration must clear even a two-point orbit");
    satellite->UpdateJ2000OribitShow(0,300);
    if(!check(frames.Settle(),"restore two-point orbit after zero display duration")) return false;
    check(twoPointCount >= 2 && vertices() && vertices()->size() == twoPointCount &&
        vertices()->front() == osg::Vec3(raw[0](0),raw[0](1),raw[0](2)) &&
        vertices()->back() == osg::Vec3(raw[1](0),raw[1](1),raw[1](2)),
        "nonzero display duration must restore the original complete curved two-point orbit");
    return passed;
}

class MapObserver final:public IMapMessageObserver
{
public:
    explicit MapObserver(IMap* target):map(target)
    {
        map->SubMessage(this);
    }
    ~MapObserver()
    {
        map->UnSubMessage(this);
    }

    void MapTypeChanged(MapType type) override
    {
        const auto state = ReadMapState(map);
        consistent = consistent && state.node.valid() &&
            state.srs.valid() && state.terrain.valid() &&
            state.type == type && map->GetMapType() == type &&
            state.node->getMapSRS() == state.srs.get() &&
            state.node->getTerrain() == state.terrain.get() &&
            QThread::currentThread() != owner;
        types.push_back(type);
        nodes.push_back(state.node);
    }

    IMap* map;
    QThread* owner{QThread::currentThread()};
    bool consistent{true};
    std::vector<MapType> types;
    std::vector<osg::ref_ptr<osgEarth::MapNode>> nodes;
};

bool TestMapSubscriptions(IMap* map)
{
    struct Observer final:public IMapMessageObserver
    {
        void AddLayer(const std::string&) override
        {
            ++calls;
            if(!changed)
            {
                changed = true;
                map->UnSubMessage(other);
                map->SubMessage(other);
            }
        }
        Observer(IMap* source,bool& mutation):map(source),changed(mutation){}
        IMap* map;
        bool& changed;
        Observer* other{};
        unsigned calls{};
    };
    bool changed = false;
    Observer first(map,changed),second(map,changed);
    first.other = &second;
    second.other = &first;
    map->SubMessage(&first);
    map->SubMessage(&second);
    // 谁先收到都退订另一位；不依赖旧 std::set 的地址排序。
    auto one = map->CreateLayer("observer lifecycle one");
    const bool oldExcluded = first.calls + second.calls == 1;
    auto two = map->CreateLayer("observer lifecycle two");
    const bool freshDelivered = first.calls + second.calls == 3;
    map->UnSubMessage(&first);
    map->UnSubMessage(&second);
    map->RemoveLayer(one);
    map->RemoveLayer(two);
    if(!oldExcluded || !freshDelivered)
        std::cerr << "FAIL: map notification must distinguish old and replacement subscriptions"
            << std::endl;

    struct ReplacementObserver final:public IMapMessageObserver
    {
        void AddLayer(const std::string& name) override
        {
            if(changed) return;
            changed = true; // 同名重建会重入通知，只替换一次。
            removed = map->RemoveLayer(name);
            replacement = map->CreateLayer(name);
        }
        IMap* map{};
        IMapLayer* replacement{};
        bool changed{};
        bool removed{};
    } replacementObserver;
    replacementObserver.map = map;
    map->SubMessage(&replacementObserver);
    const std::string name = "observer lifecycle replacement";
    auto obsolete = map->CreateLayer(name);
    map->UnSubMessage(&replacementObserver);
    const bool originalInvalidated = obsolete == nullptr;
    const bool replacementValid = replacementObserver.removed &&
        replacementObserver.replacement &&
        map->CreateLayer(name) == replacementObserver.replacement &&
        replacementObserver.replacement->GetLayerName() == name;
    if(!originalInvalidated || !replacementValid)
        std::cerr << "FAIL: reentrant layer replacement must invalidate the original create result"
            " and preserve the replacement" << std::endl;
    map->RemoveLayer(name);
    return oldExcluded && freshDelivered && originalInvalidated && replacementValid;
}

bool TestTrackingLifecycle(ISceneGraph* scene,ISceneGraph* other,MapFrames& frames)
{
    bool passed = true;
    const auto expect = [&passed](bool condition,const char* message) {
        if(!condition) { passed = false; std::cerr << "FAIL: " << message << std::endl; }
    };
    auto viewport = scene->GetMainWindow()->GetMainViewPoint();
    auto view = viewport->AsOsgViewPoint()->GetOsgView();
    auto first = scene->GetPlot()->CreateSceneGroup(STANDARD_GROUP);
    auto second = scene->GetPlot()->CreateSceneGroup(STANDARD_GROUP);
    auto foreign = other->GetPlot()->CreateSceneGroup(STANDARD_GROUP);
    if(!first || !second || !foreign) return false;
    first->AsOsgSceneNode()->SetCanDelete(false);
    second->AsOsgSceneNode()->SetCanDelete(false);
    foreign->AsOsgSceneNode()->SetCanDelete(false);
    osg::ref_ptr<osgGA::CameraManipulator> original = view->getCameraManipulator();
    const auto tracking = [&](ISceneNode* target) {
        auto tracker = dynamic_cast<osgGA::NodeTrackerManipulator*>(view->getCameraManipulator());
        return viewport->GetTrackNode() == target && tracker &&
            tracker->getTrackNode() == target->AsOsgSceneNode()->GetRealNode();
    };
    viewport->SetTrackNode(first);
    if(!frames.Settle()) return false;
    expect(tracking(first),"tracking A must install a real node tracker");
    auto tracker = dynamic_cast<osgGA::NodeTrackerManipulator*>(view->getCameraManipulator());
    if(!tracker) return false;
    const double previousDistance = tracker->getDistance();
    SceneViewPoint trackPoint;
    trackPoint.fDistance = static_cast<float>(previousDistance * 2.0 + 100.0);
    viewport->SetTrackViewPoint(trackPoint);
    expect(tracker->getDistance() == previousDistance,
        "track viewpoint request must defer real tracker mutation until the next frame");
    if(!frames.Settle()) return false;
    expect(JUDGE_FLOAT_EQUAL(tracker->getDistance(),trackPoint.fDistance),
        "next frame must apply the requested distance to the real tracker");
    viewport->SetTrackNode(second);
    if(!frames.Settle()) return false;
    expect(tracking(second),"tracking A to B must retarget the real node tracker");
    viewport->SetTrackNode(foreign);
    if(!frames.Settle()) return false;
    expect(tracking(second),"foreign tracking request must preserve the prior target and tracker");
    viewport->SetTrackNode(nullptr);
    if(!frames.Settle()) return false;
    expect(!viewport->GetTrackNode() && view->getCameraManipulator() == original.get(),
        "cancel after A to B must restore the original map manipulator");

    viewport->SetTrackNode(first);
    if(!frames.Settle()) return false;
    auto lifetime = first->AsOsgSceneNode()->GetLifetime();
    first->AsOsgSceneNode()->SetCanDelete(true);
    for(unsigned i = 0; i != 6; ++i) scene->GetPlot()->FreeNoUseSceneNode();
    // 不再解引用 first；弱生命期与公开查询共同证明工厂回收后的安全失效。
    expect(lifetime.expired(),"tracked wrapper must remain collectible by its owning factory");
    if(!frames.Settle()) return false;
    expect(!viewport->GetTrackNode() && view->getCameraManipulator() == original.get(),
        "collected target must clear tracking and restore the map manipulator");

    viewport->SetTrackNode(second);
    if(!frames.Settle()) return false;
    scene->GetMap()->ChangeMapType(MAP_3D);
    if(!frames.Settle()) return false;
    expect(tracking(second),"map switch must retain the live tracking target");
    viewport->SetTrackNode(nullptr);
    if(!frames.Settle()) return false;
    expect(!viewport->GetTrackNode() &&
        !dynamic_cast<osgGA::NodeTrackerManipulator*>(view->getCameraManipulator()) &&
        view->getCameraManipulator()->getNode() == ReadMapState(scene->GetMap()).node.get(),
        "exit tracking after map switch must bind the current map");
    scene->GetMap()->ChangeMapType(MAP_2D);
    if(!frames.Settle()) return false;
    second->AsOsgSceneNode()->SetCanDelete(true);
    foreign->AsOsgSceneNode()->SetCanDelete(true);
    return passed;
}

// 只按公开 OSG 图关系寻找实际节点，不依赖插件内部节点名称或层级。
class FindMapNode final:public osg::NodeVisitor
{
public:
    explicit FindMapNode(osg::Node* target):
        osg::NodeVisitor(osg::NodeVisitor::TRAVERSE_ALL_CHILDREN),wanted(target)
    {
        setNodeMaskOverride(~0u);
    }
    void apply(osg::Node& node) override
    {
        visited.insert(&node);
        if(&node == wanted)
        {
            found = true;
            matrix = osg::computeLocalToWorld(getNodePath());
        }
        traverse(node);
    }
    osg::Node* wanted;
    bool found{false};
    osg::Matrixd matrix;
    std::set<osg::Node*> visited;
};

bool ValidMap(IMap* map,MapType type,bool threeDimensional)
{
    const auto state = ReadMapState(map);
    return state.type == type && map->GetMapType() == type &&
        state.node.valid() && state.srs.valid() && state.terrain.valid() &&
        state.node->getMapSRS() == state.srs.get() &&
        state.node->getTerrain() == state.terrain.get() &&
        state.Is3D() == threeDimensional;
}

bool WriteEarth(const QString& path,bool threeDimensional)
{
    QFile file(path);
    if(!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
    {
        return false;
    }
    // 无外部图层和网络资源，修复时写回同一路径。
    const QByteArray contents = threeDimensional ?
        "<map name=\"NodeFrame globe\" type=\"geocentric\" version=\"3\">"
        "<options><profile>global-geodetic</profile></options></map>\n" :
        "<map name=\"NodeFrame plane\" type=\"projected\" version=\"3\">"
        "<options><profile>plate-carree</profile></options></map>\n";
    const bool written = file.write(contents) == contents.size();
    file.close();
    return written && file.error() == QFileDevice::NoError;
}

std::set<osg::Node*> VisibleChildren(osg::Node* node)
{
    std::set<osg::Node*> children;
    auto group = node ? node->asGroup() : nullptr;
    if(group && group->getNodeMask() != 0)
    {
        for(unsigned i = 0; i != group->getNumChildren(); ++i)
        {
            auto child = group->getChild(i);
            auto wrapper = child->asGroup();
            if(child->getNodeMask() != 0 && wrapper)
            {
                for(unsigned j = 0; j != wrapper->getNumChildren(); ++j)
                {
                    if(wrapper->getChild(j)->getNodeMask() != 0)
                    {
                        children.insert(child);
                        break;
                    }
                }
            }
        }
    }
    return children;
}

// 只统计卫星独占的真实模型图层，不依赖默认地图自带的图层数量。
std::set<osg::Node*> SatelliteLayers(IMap* map)
{
    std::set<osg::Node*> nodes;
    const auto state = ReadMapState(map);
    if(state.node)
    {
        osgEarth::LayerVector layers;
        state.node->getMap()->getLayers(layers);
        for(const auto& layer : layers)
        {
            auto visible = dynamic_cast<osgEarth::VisibleLayer*>(layer.get());
            if(visible && visible->getName().find("SatelliteShow/") == 0 &&
                visible->getNode())
            {
                nodes.insert(visible->getNode());
            }
        }
    }
    return nodes;
}

std::set<osg::Node*> LayerContents(const std::set<osg::Node*>& layers)
{
    FindMapNode visitor(nullptr);
    for(auto node : layers)
    {
        node->accept(visitor);
    }
    return visitor.visited;
}

class TerrainBindingProbe final:public ImplMapSceneNode<IMapSceneNode>
{
public:
    TerrainBindingProbe(ISceneGraph* scene,IMapLayer* owner):
        ImplMapSceneNode<IMapSceneNode>(scene),layer(owner) { Init(); }
    ~TerrainBindingProbe() override
    {
        if(!Retire()) qFatal("terrain binding probe destroyed during its frame");
        layer->RemoveSceneNode(this);
        PrepareForRemoval();
    }
    osgEarth::Terrain* BoundTerrain() const { return m_pBoundTerrain.get(); }
    osg::ref_ptr<MayTerrainCallback> Callback() const { return m_pTerrainCallback; }
    unsigned tileNotifications{0};
protected:
    void InitNode() override
    {
        ImplMapSceneNode<IMapSceneNode>::InitNode();
        SetMapSceneNode(new osg::Group);
    }
    void TileDataChanged(const osgEarth::TileKey&) override { ++tileNotifications; }
private:
    IMapLayer* layer;
};

bool TestCoverImageFrame(ISceneGraph* scene,MapFrames& frames)
{
    bool passed=true;
    const auto check=[&](bool value,const char* message) {
        if(!value) { passed=false; std::cerr << "FAIL: " << message << std::endl; } return value;
    };
    auto cover=dynamic_cast<IMapCoverImage*>(scene->GetPlot()->CreateSceneNode("IMapCoverImage"));
    IMapLayer* layer=scene->GetMap()->CreateLayer("NodeFrame cover colors");
    if(!check(cover && layer && layer->AddSceneNode(cover),"attach real cover-image plugin to its own map layer")) return false;
    if(!frames.Settle()) return false;
    const auto geometry=[&] {
        struct Find final:osg::NodeVisitor {
            Find():osg::NodeVisitor(TRAVERSE_ALL_CHILDREN) { setNodeMaskOverride(~0u); }
            void apply(osg::Geometry& value) override { found.push_back(&value); }
            std::vector<osg::ref_ptr<osg::Geometry>> found;
        } visitor;
        cover->AsOsgSceneNode()->GetRealNode()->accept(visitor);
        return visitor.found;
    };
    check(geometry().empty(),"new cover image must initially contain no grid geometry");
    CoverInfo info;
    info.nXNum=info.nYNum=2; info.dMin=0; info.dMax=1;
    info.vPosInfo={{110,25,0},{111,25,1},{110,26,0},{111,26,1}};
    const SceneColor minimum(1,0,0,.7f),maximum(0,0,1,.8f);
    std::thread initial([&] { cover->SetMinValueColor(minimum); cover->SetMaxValueColor(maximum); cover->SetCoverInfo(info); });
    initial.join();
    check(geometry().empty(),"non-render-thread cover setters must not create OSG grid objects before a frame");
    if(!frames.Settle()) return false;
    auto drawn=geometry();
    if(!check(drawn.size()==1,"real cover frame must build exactly one 2x2 grid")) return false;
    const auto validGrid=[&](osg::Geometry* value,const SceneColor& low,const SceneColor& high) {
        auto vertices=dynamic_cast<osg::Vec3Array*>(value->getVertexArray());
        auto colors=dynamic_cast<osg::Vec4dArray*>(value->getColorArray());
        if(!check(vertices && vertices->size()==4 && colors && colors->size()==4,
            "2x2 cover geometry must have four real vertices and per-vertex colors")) return false;
        const auto color=[](const SceneColor& c) { return osg::Vec4d(c.fR,c.fG,c.fB,c.fA); };
        check(colors->at(0)==color(low) && colors->at(2)==color(low) &&
            colors->at(1)==color(high) && colors->at(3)==color(high),
            "cover endpoint values must use the explicitly requested RGBA endpoint colors");
        check(value->getNumPrimitiveSets()!=0,"2x2 cover grid must have actual draw primitives");
        for(unsigned primitive=0;primitive!=value->getNumPrimitiveSets();++primitive)
            for(unsigned index=0;index!=value->getPrimitiveSet(primitive)->getNumIndices();++index)
                check(value->getPrimitiveSet(primitive)->index(index)<vertices->size(),"cover grid draw indices must remain within its real vertex array");
        return true;
    };
    validGrid(drawn.front().get(),minimum,maximum);
    osg::observer_ptr<osg::Geometry> previous=drawn.front().get();
    const SceneColor nextMinimum(0,1,0,.6f),nextMaximum(1,1,0,.5f);
    std::thread recolor([&] { cover->SetMinValueColor(nextMinimum); cover->SetMaxValueColor(nextMaximum); });
    recolor.join();
    check(geometry().size()==1 && geometry().front().get()==previous.get(),"color-only cover setters must preserve old OSG geometry until the next frame");
    validGrid(drawn.front().get(),minimum,maximum);
    drawn.clear();
    if(!frames.Settle() || !frames.Settle()) return false;
    drawn=geometry();
    check(!previous.valid(),"color-only grid rebuilding must release the detached previous coverage geometry");
    if(check(drawn.size()==1,"color-only update must replace rather than append grid geometry"))
        validGrid(drawn.front().get(),nextMinimum,nextMaximum);
    check(scene->GetMap()->RemoveLayer(layer) && !layer,"remove independent cover-image test layer");
    return frames.Settle() && passed;
}

bool TestMapMouseFrames(ISceneGraph* scene,MapFrames& frames,const QString& directory)
{
    bool passed=true;
    const auto check=[&](bool value,const char* message) {
        if(!value) { passed=false; std::cerr << "FAIL: " << message << std::endl; } return value;
    };
    auto map=scene->GetMap();
    auto input=dynamic_cast<IWindowMessageObserver*>(map);
    auto render=dynamic_cast<QtRender*>(scene->SceneGraphRender());
    auto port=scene->GetMainWindow()->GetMainViewPoint();
    auto view=port->AsOsgViewPoint()->GetOsgView();
    if(!check(input && render,"real map must expose its public window message callbacks")) return false;
    SceneViewPoint camera;
    camera.stPos=ScenePos{30,20,0}; camera.fDistance=1000000; camera.fElev=90;
    port->SetViewPoint(camera,0);
    if(!frames.Settle()) return false;
    struct Messages final:IMapMessageObserver
    {
        struct Event { char kind; MouseButtonMask button; ScenePos position; };
        explicit Messages(IMap* source):map(source) { map->SubMessage(this); }
        ~Messages() { map->UnSubMessage(this); }
        void MousePos(double x,double y,double z) override { events.push_back({'M',UNKNOWN_BUTTON,{x,y,z}}); }
        void MouseDown(MouseButtonMask b,double x,double y,double z) override { events.push_back({'D',b,{x,y,z}}); }
        void MouseDblClick(MouseButtonMask b,double x,double y,double z) override { events.push_back({'B',b,{x,y,z}}); }
        IMap* map;
        std::vector<Event> events;
    } messages(map);
    const auto viewport=view->getCamera()->getViewport();
    const int cx=static_cast<int>(viewport->width()/2),cy=static_cast<int>(viewport->height()/2);
    int pixels[4][2]{{cx-10,cy},{cx,cy+10},{cx+10,cy},{cx,cy-10}};
    ScenePos expected[4];
    bool converted=true;
    const auto convert=[&] {
        converted=true;
        if(!QMetaObject::invokeMethod(render,[&] {
            for(unsigned i=0;i!=4;++i) {
                int x=pixels[i][0],y=pixels[i][1];
                converted=map->ConvertCoord(x,y,expected[i],0) && converted;
            }
        },Qt::BlockingQueuedConnection)) converted=false;
        return check(converted,"mouse samples must first convert successfully against a stabilized real plane camera");
    };
    const auto matches=[](const ScenePos& a,const ScenePos& b) {
        return std::abs(a.dX-b.dX)<1e-5 && std::abs(a.dY-b.dY)<1e-5 && std::abs(a.dZ-b.dZ)<1;
    };
    if(!convert()) return false;
    input->MouseMove(UNKNOWN_BUTTON,pixels[0][0],pixels[0][1]);
    input->MouseMove(UNKNOWN_BUTTON,pixels[1][0],pixels[1][1]);
    input->MouseDown(LEFT_MOUSE_BUTTON,pixels[2][0],pixels[2][1]);
    input->MouseMove(UNKNOWN_BUTTON,pixels[3][0],pixels[3][1]);
    input->MouseDblClick(RIGHT_MOUSE_BUTTON,pixels[0][0],pixels[0][1]);
    check(messages.events.empty(),"map mouse coordinates must be delivered at the frame boundary, not from stale previous values");
    if(!frames.Settle()) return false;
    QCoreApplication::sendPostedEvents(nullptr,QEvent::MetaCall);
    check(messages.events.size()==4 && messages.events[0].kind=='M' && matches(messages.events[0].position,expected[1]) &&
        messages.events[1].kind=='D' && messages.events[1].button==LEFT_MOUSE_BUTTON && matches(messages.events[1].position,expected[2]) &&
        messages.events[2].kind=='M' && matches(messages.events[2].position,expected[3]) &&
        messages.events[3].kind=='B' && messages.events[3].button==RIGHT_MOUSE_BUTTON && matches(messages.events[3].position,expected[0]),
        "mouse order must preserve down/double coordinates and merge only consecutive move events");
    messages.events.clear();
    input->MouseMove(UNKNOWN_BUTTON,pixels[0][0],pixels[0][1]);
    map->UnSubMessage(&messages); map->SubMessage(&messages);
    if(!frames.Settle()) return false;
    QCoreApplication::sendPostedEvents(nullptr,QEvent::MetaCall);
    check(messages.events.empty(),"queued mouse coordinates must not reach a replacement subscription at the same address");
    input->MouseMove(UNKNOWN_BUTTON,pixels[0][0],pixels[0][1]);
    map->ChangeMapType(MAP_3D);
    if(!frames.Settle()) return false;
    QCoreApplication::sendPostedEvents(nullptr,QEvent::MetaCall);
    check(messages.events.empty(),"map replacement must discard coordinates queued against the previous map");
    map->ChangeMapType(MAP_2D);
    if(!frames.Settle() || !convert()) return false;
    check(!map->LoadUserMap(QDir(directory).filePath("mouse-missing.earth").toStdString(),false,true),
        "missing mouse fixture map must fail without replacing the valid plane");
    input->MouseDown(LEFT_MOUSE_BUTTON,pixels[2][0],pixels[2][1]);
    if(!frames.Settle()) return false;
    QCoreApplication::sendPostedEvents(nullptr,QEvent::MetaCall);
    check(messages.events.size()==1 && messages.events[0].kind=='D' && matches(messages.events[0].position,expected[2]),
        "after a failed map load mouse down must convert its current pixel instead of replaying old coordinates");
    return passed;
}

bool TestMapReattachmentAndViewports(ISceneGraph* scene,ISceneGraph* peer,
    MapFrames& frames,MapFrames& peerFrames,QOpenGLContext& shared,const QString& directory)
{
    bool passed = true;
    const auto check = [&passed](bool condition,const char* message) {
        if(!condition) { passed = false; std::cerr << "FAIL: " << message << std::endl; }
        return condition;
    };
    auto map = scene->GetMap();
    const auto peerState = ReadMapState(peer->GetMap());
    auto main = scene->GetMainWindow();
    IWindow* child = scene->CreateNewWindow();
    IViewPort* extra = main->CreateViewPoint();
    if(!check(child && extra,"create extra main viewport and child window before switching maps"))
        return false;
    std::vector<IViewPort*> ports{main->GetMainViewPoint(),extra,
        child->GetMainViewPoint(),child->CreateViewPoint()};
    const auto viewOf = [](IViewPort* port) -> osgViewer::View* {
        auto osgPort = port ? port->AsOsgViewPoint() : nullptr;
        return osgPort ? osgPort->GetOsgView() : nullptr;
    };
    const auto checkViews = [&](bool rotating = false) {
        const auto state = ReadMapState(map);
        std::set<osg::Camera*> cameras;
        for(size_t index = 0; index < ports.size(); ++index)
        {
            auto port = ports[index];
            auto view = viewOf(port);
            const bool bound = check(view &&
                view->getSceneData() == scene->GetRoot()->AsOsgSceneNode()->GetRealNode() &&
                view->getCameraManipulator() && view->getCameraManipulator()->getNode() ==
                    (rotating ? scene->GetRoot()->AsOsgSceneNode()->GetRealNode() : state.node.get()),
                "every live viewport must use its scene root and the currently published map manipulator");
            const bool projected = check(view && view->getCamera() &&
                view->getCamera()->getProjectionMatrix()(3,3) == (state.Is3D() ? 0.0 : 1.0),
                "every viewport must use orthographic 2D or perspective 3D projection including rotation");
            if(!bound || !projected)
                std::cerr << "viewport index=" << index << " dimension=" << (state.Is3D() ? 3 : 2)
                          << " mapType=" << state.type << " selfRotate=" << state.selfRotate << std::endl;
            if(view) cameras.insert(view->getCamera());
        }
        check(cameras.size() == ports.size(),"map viewports must own independent cameras");
        auto peerView = viewOf(peer->GetMainWindow()->GetMainViewPoint());
        check(ReadMapState(peer->GetMap()).node == peerState.node && peerView &&
            peerView->getCameraManipulator() &&
            peerView->getCameraManipulator()->getNode() == peerState.node.get(),
            "viewport changes in one scene must preserve the other scene's map and camera binding");
    };
    if(!frames.Settle()) return false;
    checkViews();
    map->SetLockView(true);
    map->SetEarthSelfRotate(true);
    if(!frames.Settle()) return false;
    const auto flaggedPlane = ReadMapState(map);
    check(flaggedPlane.type == MAP_2D && !flaggedPlane.Is3D() &&
        flaggedPlane.lockView && flaggedPlane.selfRotate,
        "2D frame must publish requested lock and rotation flags without changing map dimension");
    checkViews();
    map->SetLockView(false);
    map->SetEarthSelfRotate(false);
    if(!frames.Settle()) return false;
    const auto restoredPlane = ReadMapState(map);
    check(!restoredPlane.lockView && !restoredPlane.selfRotate &&
        restoredPlane.node == flaggedPlane.node,
        "restore 2D lock and rotation flags without replacing the map");
    checkViews();
    IMapLayer* layer = map->CreateLayer("NodeFrame retained location");
    auto retained = dynamic_cast<IMapLocation*>(scene->GetPlot()->CreateSceneNode("IMapLocation"));
    auto reference = dynamic_cast<IMapLocation*>(scene->GetPlot()->CreateSceneNode("IMapLocation"));
    if(!check(layer && retained && reference,"create retained and reference map locations"))
        return false;
    // 探针只读既有模板的受保护绑定，不改变生产接口；析构同时解除真实图层挂接。
    auto terrainProbe = std::make_unique<TerrainBindingProbe>(scene,layer);
    check(layer->AddSceneNode(terrainProbe.get()) != 0,"attach terrain probe to the real retained-node layer");
    retained->AsOsgSceneNode()->SetCanDelete(false);
    ScenePos position;
    position.dX = 30; position.dY = 20; position.dZ = 1000;
    retained->SetGeoPos(position);
    reference->SetGeoPos(position);
    layer->AddSceneNode(retained);
    layer->AddSceneNode(reference);
    if(!frames.Settle()) return false;
    osg::ref_ptr<osgEarth::Terrain> formerTerrain = terrainProbe->BoundTerrain();
    auto formerCallback = terrainProbe->Callback();
    check(formerTerrain == ReadMapState(map).terrain && formerCallback.valid(),
        "initial real frame must bind the terrain probe to the published map terrain");
    auto retainedNode = retained->AsOsgSceneNode()->GetOsgNode();
    auto referenceNode = reference->AsOsgSceneNode()->GetOsgNode();
    const auto checkLocation = [&] {
        const auto state = ReadMapState(map);
        FindMapNode actual(retainedNode),expected(referenceNode);
        state.node->accept(actual);
        state.node->accept(expected);
        auto horizon = dynamic_cast<osgEarth::HorizonCullCallback*>(retainedNode->getCullCallback());
        check(actual.found && expected.found && actual.matrix == expected.matrix &&
            horizon && horizon->getEnabled() == state.Is3D(),
            "reattached initialized location must match the live reference transform and horizon mode");
    };
    layer->RemoveSceneNode(retained);
    layer->RemoveSceneNode(terrainProbe.get());
    if(!frames.Settle()) return false;
    constexpr double dateBeforeFirstGlobe=59999.125;
    map->UpdateDate(dateBeforeFirstGlobe);
    map->SetShowAtmosphere(false);
    map->ChangeMapType(MAP_3D);
    if(!frames.Settle()) return false;
    checkViews();
    {
        const auto globe=ReadMapState(map);
        std::vector<osg::ref_ptr<osg::Node>> atmosphereRoots;
        for(auto parent : globe.node->getParents())
        {
            bool hasLight=false;
            for(unsigned index=0; index!=parent->getNumChildren(); ++index)
                hasLight=hasLight || dynamic_cast<osg::LightSource*>(parent->getChild(index))!=nullptr;
            if(!hasLight) continue;
            for(unsigned index=0; index!=parent->getNumChildren(); ++index)
            {
                auto node=parent->getChild(index);
                if(node==globe.node.get() || dynamic_cast<osg::LightSource*>(node)) continue;
                auto group=node->asGroup();
                if(group)
                    for(unsigned child=0; child!=group->getNumChildren(); ++child)
                        atmosphereRoots.push_back(group->getChild(child));
            }
        }
        // GetRealNode is a program wrapper; visibility masks belong to its
        // real drawable roots. Locate them by graph relationships, not indices.
        check(std::abs(map->getSimulationTime()-dateBeforeFirstGlobe)<1e-8 && !atmosphereRoots.empty() &&
            std::all_of(atmosphereRoots.begin(),atmosphereRoots.end(),[](const auto& node) { return node->getNodeMask()==0; }),
            "first 3D initialization must preserve the earlier date and keep actual atmosphere drawing roots hidden");
        map->SetShowAtmosphere(true);
        if(!frames.Settle()) return false;
        check(!atmosphereRoots.empty() &&
            std::all_of(atmosphereRoots.begin(),atmosphereRoots.end(),[](const auto& node) { return node->getNodeMask()!=0; }) &&
            std::abs(map->getSimulationTime()-dateBeforeFirstGlobe)<1e-8,
            "the same scene must enable actual atmosphere node masks without replacing its requested date");
    }
    // 此子窗口尚未创建 Qt 上下文；地图状态也必须刷新其待接入视口。
    auto childWindow = dynamic_cast<QtWindow*>(child);
    check(childWindow && !childWindow->GetOsgWindow()->IsInit(),
        "child viewports must receive map changes before their rendering context exists");
    layer->AddSceneNode(retained);
    layer->RemoveSceneNode(retained);
    check(layer->AddSceneNode(terrainProbe.get()) != 0,"queue terrain probe reattachment after switching maps");
    layer->RemoveSceneNode(terrainProbe.get());
    if(!frames.Settle()) return false;
    check(terrainProbe->BoundTerrain() == formerTerrain.get() && terrainProbe->Callback() == formerCallback,
        "canceled reattachment must preserve the detached node's previous terrain and callback");
    FindMapNode canceled(retainedNode);
    ReadMapState(map).node->accept(canceled);
    check(!canceled.found,"add then remove before a frame must not resurrect the detached location");
    const auto retainedID = layer->AddSceneNode(retained);
    check(layer->AddSceneNode(terrainProbe.get()) != 0,"commit a live terrain probe reattachment");
    // 同帧两份图层挂接请求：撤销第二份不能覆盖仍有效的第一份。
    IMapLayer* transientLayer = map->CreateLayer("NodeFrame transient retained location");
    if(check(transientLayer != nullptr,"create second layer for same-frame retained-node cancellation"))
    {
        check(transientLayer->AddSceneNode(retained) != 0,
            "same retained node must attach to a second layer before its frame");
        transientLayer->Clear();
        check(map->RemoveLayer(transientLayer) && !transientLayer,
            "remove cleared second layer while preserving first-layer reattachment");
    }
    if(!frames.Settle()) return false;
    auto currentCallback = terrainProbe->Callback();
    const auto rebound = ReadMapState(map);
    check(terrainProbe->BoundTerrain() == rebound.terrain.get() && rebound.terrain != formerTerrain &&
        currentCallback.valid() && currentCallback != formerCallback,
        "effective reattachment must replace both previous terrain binding and callback");
    if(formerTerrain && formerCallback && currentCallback)
    {
        const osgEarth::TileKey key(0,0,0,rebound.node->getMap()->getProfile());
        osgEarth::TerrainCallbackContext oldContext(formerTerrain.get()),newContext(rebound.terrain.get());
        formerCallback->onTileUpdate(key,nullptr,oldContext);
        check(formerCallback->TakeTiles().empty(),"retired terrain callback must reject late tile notifications");
        const auto notifications = terrainProbe->tileNotifications;
        currentCallback->onTileUpdate(key,nullptr,newContext);
        if(!frames.Settle()) return false;
        check(terrainProbe->tileNotifications > notifications,
            "replacement terrain callback must deliver tiles through the real render frame mailbox");
    }
    checkLocation();
    check(retainedID != 0 && layer->AddSceneNode(retained) == retainedID,
        "reattachment must preserve duplicate-add identity in the existing layer");
    IViewPort* late = main->CreateViewPoint();
    ports.push_back(late);
    if(!frames.Settle()) return false;
    checkViews();
    // 在排队切图期间销毁并重建尚未接入渲染器的窗口和附加视口。
    map->ChangeMapType(MAP_2D);
    check(main->DeleteViewPoint(late) && !late,"delete late viewport while map change is pending");
    ports.pop_back();
    check(scene->DeleteWindow(child) && !child,"delete uninitialized child while map change is pending");
    ports.resize(2);
    child = scene->CreateNewWindow();
    if(!check(child != nullptr,"recreate child before pending map is published")) return false;
    ports.push_back(child->GetMainViewPoint());
    ports.push_back(child->CreateViewPoint());
    layer->RemoveSceneNode(retained);
    if(!frames.Settle()) return false;
    checkViews();
    const auto secondID = layer->AddSceneNode(retained);
    if(!frames.Settle()) return false;
    checkLocation();
    check(secondID != 0 && layer->AddSceneNode(retained) == secondID,
        "same layer must accept retained location after the reverse dimension switch");
    childWindow = dynamic_cast<QtWindow*>(child);
    if(!check(childWindow && childWindow->GetOsgWindow()->InitContext(&shared) && frames.Settle(),
        "initialize rebuilt child context and render its pending viewports")) return false;
    checkViews();
    const auto beforeCancel = ReadMapState(map);
    map->ChangeMapType(MAP_3D);
    map->ChangeMapType(MAP_2D);
    check(!map->LoadUserMap(QDir(directory).filePath("viewport-missing.earth").toStdString(),false,true),
        "reject missing viewport map without disturbing the canceled request");
    if(!frames.Settle() || !peerFrames.Settle()) return false;
    check(ReadMapState(map).node == beforeCancel.node && map->GetMapType() == MAP_2D,
        "cancel and failure must preserve all viewports' current default map identity");
    checkViews();
    auto extraView = viewOf(extra);
    if(!check(extraView != nullptr,"extra viewport must expose a real OSG view")) return false;
    const auto otherCamera = viewOf(ports.front())->getCamera();
    const osg::Matrixd otherCameraBefore = otherCamera->getViewMatrix();
    extra->SetTrackNode(reference);
    if(!frames.Settle()) return false;
    check(extra->GetTrackNode() == reference &&
        dynamic_cast<osgGA::NodeTrackerManipulator*>(extraView->getCameraManipulator()),
        "additional viewport must track the actual retained map layer reference");
    check(otherCamera->getViewMatrix() == otherCameraBefore,
        "tracking in one viewport must not change another viewport camera");
    const QString firstPath = QDir(directory).filePath("viewport-first.earth");
    const QString nextPath = QDir(directory).filePath("viewport-next.earth");
    if(!check(WriteEarth(firstPath,true) && map->LoadUserMap(firstPath.toStdString(),false,true) &&
        frames.Settle(),"switch maps while an additional viewport is tracking")) return false;
    check(ValidMap(map,MAP_USER,true),"tracking switch must publish a geocentric user map");
    check(extra->GetTrackNode() == reference &&
        dynamic_cast<osgGA::NodeTrackerManipulator*>(extraView->getCameraManipulator()),
        "map change must preserve tracking in the additional viewport");
    auto tracker = dynamic_cast<osgGA::NodeTrackerManipulator*>(extraView->getCameraManipulator());
    osg::NodePath trackPath;
    check(tracker && tracker->getTrackNode() == reference->AsOsgSceneNode()->GetRealNode() &&
        tracker->getTrackNodePath().getNodePath(trackPath) &&
        std::find(trackPath.begin(),trackPath.end(),ReadMapState(map).node.get()) != trackPath.end(),
        "2D to 3D tracking must retain the real target through the currently published map node path");
    extra->SetTrackNode(nullptr);
    if(!frames.Settle()) return false;
    checkViews();
    auto primary = main->GetMainViewPoint();
    SceneViewPoint primaryRequest,extraRequest;
    primaryRequest.stPos = ScenePos{10,35,500};
    primaryRequest.fDistance = 150000;
    primaryRequest.fElev = 45;
    extraRequest.stPos = ScenePos{-65,-20,2000};
    extraRequest.fDistance = 800000;
    extraRequest.fElev = 60;
    primary->SetViewPoint(primaryRequest,0);
    extra->SetViewPoint(extraRequest,0);
    if(!frames.Settle()) return false;
    const auto readGeographicView = [&](IViewPort* port) {
        SceneViewPoint actual;
        auto view = viewOf(port);
        auto manipulator = view ? dynamic_cast<osgEarth::Util::EarthManipulator*>(
            view->getCameraManipulator()) : nullptr;
        if(!check(manipulator != nullptr,"read actual geographic manipulator after its render frame"))
            return actual;
        auto viewpoint = manipulator->getViewpoint();
        if(!check(viewpoint.focalPoint().isSet() && viewpoint.focalPoint()->isValid() &&
            viewpoint.focalPoint()->makeGeographic() && viewpoint.range().isSet(),
            "actual EarthManipulator viewpoint must contain a valid geographic focus and range"))
            return actual;
        actual.stPos = ScenePos{viewpoint.focalPoint()->x(),viewpoint.focalPoint()->y(),
            viewpoint.focalPoint()->z()};
        actual.fDistance = viewpoint.range()->as(osgEarth::Units::METERS);
        return actual;
    };
    const auto sameGeographicView = [](const SceneViewPoint& actual,const SceneViewPoint& expected) {
        return std::abs(actual.stPos.dX - expected.stPos.dX) < 1e-5 &&
            std::abs(actual.stPos.dY - expected.stPos.dY) < 1e-5 &&
            std::abs(actual.stPos.dZ - expected.stPos.dZ) < 1.0 &&
            std::abs(actual.fDistance - expected.fDistance) < std::max(1.0,expected.fDistance * 1e-4);
    };
    const auto primaryGeographic = readGeographicView(primary);
    const auto extraGeographic = readGeographicView(extra);
    check(sameGeographicView(primaryGeographic,primaryRequest),
        "primary viewport must apply its requested geographic focus and range");
    check(sameGeographicView(extraGeographic,extraRequest),
        "extra viewport must apply its distinct requested geographic focus and range");
    const auto checkGeographicViews = [&](const char* stage) {
        IViewPort* actualPorts[]{primary,extra};
        const SceneViewPoint expectedViews[]{primaryGeographic,extraGeographic};
        for(unsigned index = 0; index != 2; ++index)
        {
            const auto actual = readGeographicView(actualPorts[index]);
            const auto& expected = expectedViews[index];
            if(!check(sameGeographicView(actual,expected),index == 0 ?
                "primary viewport must preserve its own geographic focus and range across map changes" :
                "extra viewport must preserve its own geographic focus and range across map changes"))
                std::cerr << std::setprecision(12) << "geographic stage=" << stage
                          << " viewport=" << (index == 0 ? "primary" : "extra")
                          << " actual focus=" << actual.stPos.dX << ',' << actual.stPos.dY << ',' << actual.stPos.dZ
                          << " range=" << actual.fDistance
                          << " expected focus=" << expected.stPos.dX << ',' << expected.stPos.dY << ',' << expected.stPos.dZ
                          << " range=" << expected.fDistance << std::endl;
        }
    };
    auto render = dynamic_cast<QtRender*>(scene->SceneGraphRender());
    if(!check(render != nullptr,"terrain viewpoint regression requires the real Qt renderer")) return false;
    const auto checkTerrainViewpoints = [&](const char* stage,
        const SceneViewPoint& expectedPrimary,const SceneViewPoint& expectedExtra) {
        IViewPort* actualPorts[]{primary,extra};
        const SceneViewPoint expectedViews[]{expectedPrimary,expectedExtra};
        osg::ref_ptr<osgEarth::Util::EarthManipulator> manipulators[2];
        for(unsigned index = 0; index != 2; ++index)
        {
            manipulators[index] = dynamic_cast<osgEarth::Util::EarthManipulator*>(
                viewOf(actualPorts[index])->getCameraManipulator());
            if(!check(manipulators[index].valid(),"terrain callback requires the current real EarthManipulator"))
                return false;
            check(sameGeographicView(readGeographicView(actualPorts[index]),expectedViews[index]),
                "terrain callback must start from the expected live geographic viewpoint");
        }
        const auto state = ReadMapState(map);
        bool delivered = true;
        const bool invoked = QMetaObject::invokeMethod(render,[&] {
            for(unsigned index = 0; index != 2; ++index)
            {
                auto viewpoint = manipulators[index]->getViewpoint();
                if(!check(state.node && state.terrain && state.node->getTerrainEngine() &&
                    viewpoint.focalPoint().isSet() && viewpoint.focalPoint()->isValid(),
                    "terrain callback must use the live map terrain and manipulator focus"))
                { delivered = false; continue; }
                const auto key = state.node->getMap()->getProfile()->createTileKey(viewpoint.focalPoint().get(),0);
                if(!check(key.valid() && key.getExtent().contains(viewpoint.focalPoint()->x(),
                    viewpoint.focalPoint()->y(),viewpoint.focalPoint()->getSRS()),
                    "real terrain tile key must cover this viewport's actual focus"))
                { delivered = false; continue; }
                osgEarth::TerrainCallbackContext context(state.terrain.get());
                manipulators[index]->handleTileUpdate(key,state.node->getTerrainEngine()->getNode(),context);
                const auto afterCallback = readGeographicView(actualPorts[index]);
                if(!check(sameGeographicView(afterCallback,expectedViews[index]),
                    "real tile callback must immediately preserve the expected geographic focus and range"))
                    std::cerr << std::setprecision(12) << "terrain callback stage=" << stage << " viewport=" << index
                              << " focus=" << afterCallback.stPos.dX << ',' << afterCallback.stPos.dY << ','
                              << afterCallback.stPos.dZ << " range=" << afterCallback.fDistance << std::endl;
            }
        },Qt::BlockingQueuedConnection);
        if(!check(invoked,"execute real terrain callbacks on the Qt render thread") || !delivered) return false;
        // Check both the first frame and a later frame; neither may replay an old request.
        for(unsigned delivery = 0; delivery != 2; ++delivery)
        {
            if(!frames.Settle()) return false;
            for(unsigned index = 0; index != 2; ++index)
            {
                const auto actual = readGeographicView(actualPorts[index]);
                if(!check(viewOf(actualPorts[index])->getCameraManipulator() == manipulators[index].get() &&
                    sameGeographicView(actual,expectedViews[index]),
                    "real terrain update and late frames must preserve the same manipulator's geographic view"))
                    std::cerr << std::setprecision(12) << "terrain stage=" << stage << " viewport=" << index
                              << " lateFrame=" << delivery << " focus=" << actual.stPos.dX << ','
                              << actual.stPos.dY << ',' << actual.stPos.dZ << " range=" << actual.fDistance << std::endl;
            }
        }
        return true;
    };
    const auto firstUser = ReadMapState(map);
    if(!check(WriteEarth(nextPath,true) && map->LoadUserMap(nextPath.toStdString(),false,true) &&
        frames.Settle(),"replace user map without changing dimension across all viewports")) return false;
    check(ValidMap(map,MAP_USER,true) && ReadMapState(map).node != firstUser.node,
        "same-dimension viewport regression must publish a new geocentric user map node");
    checkViews();
    checkGeographicViews("same-dimension replacement");
    check(checkTerrainViewpoints("same-dimension replacement",primaryRequest,extraRequest),
        "same-dimension replacement must retain business viewpoints through real terrain callbacks");
    map->SetEarthSelfRotate(true);
    if(!frames.Settle()) return false;
    checkViews(true);
    const auto rotatingUser = ReadMapState(map);
    const QString rotatingPath = QDir(directory).filePath("viewport-rotating.earth");
    if(!check(WriteEarth(rotatingPath,true) && map->LoadUserMap(rotatingPath.toStdString(),false,true) &&
        frames.Settle(),"replace same-dimension user map while self rotation is enabled")) return false;
    check(ValidMap(map,MAP_USER,true) && ReadMapState(map).selfRotate &&
        ReadMapState(map).node != rotatingUser.node,
        "same-dimension user replacement must retain active self rotation on a new map node");
    checkViews(true);
    map->SetEarthSelfRotate(false);
    if(!frames.Settle()) return false;
    checkViews();
    checkGeographicViews("rotation replacement then rotation disabled");
    check(checkTerrainViewpoints("rotation restored",primaryRequest,extraRequest),
        "rotation restoration must retain business viewpoints through real terrain callbacks");
    osg::ref_ptr<CMyEarthManipulator> manual = dynamic_cast<CMyEarthManipulator*>(
        viewOf(primary)->getCameraManipulator());
    if(!check(manual.valid(),"manual interaction must use the real project EarthManipulator")) return false;
    osg::Matrixd beforePan,afterPan;
    const bool panned = QMetaObject::invokeMethod(render,[&] {
        beforePan = manual->getInverseMatrix();
        manual->pan(.08,-.05);
        afterPan = manual->getInverseMatrix();
    },Qt::BlockingQueuedConnection);
    if(!check(panned,"execute actual manual pan on the Qt render thread")) return false;
    if(!frames.Settle()) return false;
    const auto manuallyMoved = readGeographicView(primary);
    check(beforePan != afterPan && !sameGeographicView(manuallyMoved,primaryRequest),
        "real manual pan must change camera pose and geographic focus without a new setter request");
    check(checkTerrainViewpoints("after manual pan",manuallyMoved,extraRequest),
        "terrain events must retain the actually panned view instead of replaying the old request");
    check(manual->getInverseMatrix() != beforePan &&
        !sameGeographicView(readGeographicView(primary),primaryRequest),
        "late terrain frames must not return the manually moved camera to its old pose or focus");
    const SceneViewPoint previousView = primary->GetViewPoint();
    SceneViewPoint relocated = previousView;
    relocated.stPos = ScenePos{20,40,1000};
    const auto independentView = readGeographicView(extra);
    map->SetViewPos(relocated.stPos);
    if(!frames.Settle()) return false;
    const SceneViewPoint appliedView = primary->GetViewPoint();
    check(sameGeographicView(readGeographicView(primary),relocated) &&
        std::abs(appliedView.fAzimuth-previousView.fAzimuth) < .001 &&
        std::abs(appliedView.fElev-previousView.fElev) < .001 &&
        sameGeographicView(readGeographicView(extra),independentView),
        "SetViewPos must replace only the main geographic focus while retaining distance, direction and other views");
    SceneColor finalNight;
    finalNight.fR=.21f; finalNight.fG=.32f; finalNight.fB=.43f;
    auto lightState=map->AsOsgSceneNode()->GetOsgNode()->getStateSet();
    osg::Vec3 sunBefore,sunAfter;
    const bool hadSun=lightState && lightState->getUniform("atmos_v3LightDir") &&
        lightState->getUniform("atmos_v3LightDir")->get(sunBefore);
    const ScenePos finalPosition{30.15,20,1015};
    std::thread setters([&] {
        for(unsigned index=0; index!=16; ++index)
        {
            retained->SetGeoPos(index==15 ? finalPosition : ScenePos{30.0+index*.01,20,1000.0+index});
            retained->SetTerrainType(index%2 ? IMapSceneNode::ABSOLUTE_TERRAIN : IMapSceneNode::RELATIVE_TERRAIN);
            map->UpdateDate(60000.0+index*.01);
            map->SetNightColor(index==15 ? finalNight : SceneColor());
        }
    });
    const bool concurrentFrames = frames.Settle();
    setters.join();
    reference->SetGeoPos(finalPosition);
    reference->SetTerrainType(IMapSceneNode::ABSOLUTE_TERRAIN);
    if(!concurrentFrames || !frames.Settle()) return false;
    checkLocation();
    struct NightLight final:osg::NodeVisitor
    {
        NightLight():osg::NodeVisitor(TRAVERSE_ALL_CHILDREN) { setNodeMaskOverride(~0u); }
        void apply(osg::LightSource& source) override
        { if(source.getLight()) colors.push_back(source.getLight()->getAmbient()); traverse(source); }
        std::vector<osg::Vec4> colors;
    } light;
    map->AsOsgSceneNode()->GetRealNode()->accept(light);
    lightState=map->AsOsgSceneNode()->GetOsgNode()->getStateSet();
    check(std::abs(map->getSimulationTime()-60000.15) < 1e-8 &&
        hadSun && lightState && lightState->getUniform("atmos_v3LightDir") &&
        lightState->getUniform("atmos_v3LightDir")->get(sunAfter) && sunAfter!=sunBefore &&
        std::find(light.colors.begin(),light.colors.end(),osg::Vec4(finalNight.fR,finalNight.fG,finalNight.fB,finalNight.fA))!=light.colors.end(),
        "concurrent setters must publish the final date, night light and location/terrain snapshot through real frames");
    check(main->DeleteViewPoint(extra) && !extra,"delete extra main viewport after map regression");
    check(scene->DeleteWindow(child) && !child,"delete rebuilt child and its extra viewport");
    layer->RemoveSceneNode(retained);
    retained->AsOsgSceneNode()->SetCanDelete(true);
    terrainProbe.reset();
    check(map->RemoveLayer(layer) && !layer,"release retained location regression layer");
    return frames.Settle() && passed;
}

bool TestLayerVisibility(ISceneGraph* scene,ISceneGraph* peer,MapFrames& frames,MapFrames& peerFrames,
    const QString& directory)
{
    bool passed = true;
    const auto check = [&passed](bool value,const char* message) {
        if(!value) { passed = false; std::cerr << "FAIL: " << message << std::endl; }
        return value;
    };
    auto map = scene->GetMap();
    auto other = peer->GetMap();
    IMapLayer* business = map->CreateLayer("visibility shared");
    IMapLayer* peerBusiness = other->CreateLayer("visibility shared");
    if(!check(business && peerBusiness,"create independent business visibility layers")) return false;
    const auto state = ReadMapState(map);
    const auto peerState = ReadMapState(other);
    osg::ref_ptr<osgEarth::ModelLayer> shadow = new osgEarth::ModelLayer;
    osg::ref_ptr<osgEarth::ModelLayer> external = new osgEarth::ModelLayer;
    osg::ref_ptr<osgEarth::ModelLayer> peerExternal = new osgEarth::ModelLayer;
    shadow->setName("visibility shared");
    external->setName("visibility external");
    peerExternal->setName("visibility external");
    for(auto layer : {shadow.get(),external.get(),peerExternal.get()}) layer->setNode(new osg::Group);
    state.node->getMap()->addLayer(shadow.get());
    state.node->getMap()->addLayer(external.get());
    peerState.node->getMap()->addLayer(peerExternal.get());
    if(!frames.Settle() || !peerFrames.Settle()) return false;
    osgEarth::LayerVector attached;
    state.node->getMap()->getLayers(attached);
    osg::ref_ptr<osgEarth::VisibleLayer> businessModel;
    for(const auto& layer : attached)
        if(layer.get() != shadow.get() && layer->getName() == "visibility shared")
            businessModel = dynamic_cast<osgEarth::VisibleLayer*>(layer.get());
    if(!check(businessModel.valid(),"business visibility must have its real model layer attached")) return false;
    map->SetLayerVisible("visibility shared",false);
    if(!frames.Settle()) return false;
    check(!business->IsVisible() && !businessModel->getVisible() && shadow->getVisible() && peerBusiness->IsVisible(),
        "named visibility must prefer the business layer without changing same-name external or peer layers");
    business->SetVisible(false);
    map->SetLayerVisible("visibility shared");
    map->SetLayerVisible("visibility shared",false);
    map->SetLayerVisible("visibility shared",true);
    map->SetLayerVisible("visibility missing",false);
    map->SetLayerVisible("visibility missing");
    map->SetLayerVisible("visibility external",false);
    map->SetLayerVisible("visibility external");
    map->SetLayerVisible("visibility external");
    if(!frames.Settle()) return false;
    check(business->IsVisible() && businessModel->getVisible() && !external->getVisible() && shadow->getVisible() &&
        peerBusiness->IsVisible() && peerExternal->getVisible(),
        "same-frame named setters and toggles must merge with direct state and stay within their scene");
    external->setVisible(true);
    map->SetLayerVisible("visibility external",false);
    state.node->getMap()->removeLayer(external.get());
    osg::ref_ptr<osgEarth::ModelLayer> replacement = new osgEarth::ModelLayer;
    replacement->setName("visibility external");
    replacement->setNode(new osg::Group);
    state.node->getMap()->addLayer(replacement.get());
    if(!frames.Settle()) return false;
    check(external->getVisible() && replacement->getVisible(),
        "queued visibility must discard a removed external instance rather than mutate its same-name replacement");
    map->SetLayerVisible("visibility external",false);
    business->SetVisible(false);
    if(!frames.Settle()) return false;
    check(!replacement->getVisible() && !business->IsVisible(),
        "explicit external visibility and direct business visibility must both take effect");
    map->SetLayerVisible("visibility external",true);
    const QString migration = QDir(directory).filePath("visibility-migration.earth");
    if(!check(WriteEarth(migration,false) && map->LoadUserMap(migration.toStdString(),false,true) && frames.Settle(),
        "migrate business visibility to another actual map")) return false;
    const auto migrated = ReadMapState(map);
    const auto names = map->GetMapLayers();
    attached.clear();
    migrated.node->getMap()->getLayers(attached);
    const bool modelMigrated = std::any_of(attached.begin(),attached.end(),
        [&](const auto& layer) { return layer.get() == businessModel.get(); });
    if(!check(migrated.node != state.node && !business->IsVisible() && !replacement->getVisible() &&
        !businessModel->getVisible() && modelMigrated &&
        std::count(names.begin(),names.end(),"visibility shared") == 1 &&
        std::count(names.begin(),names.end(),"visibility external") == 0,
        "business visibility must migrate while pending visibility for an old map's external instance is discarded"))
        std::cerr << "visibility migration nodeChanged=" << (migrated.node != state.node)
                  << " businessVisible=" << business->IsVisible() << " modelVisible=" << businessModel->getVisible()
                  << " modelAttached=" << modelMigrated << " replacementVisible=" << replacement->getVisible()
                  << " businessNames=" << std::count(names.begin(),names.end(),"visibility shared")
                  << " externalNames=" << std::count(names.begin(),names.end(),"visibility external") << std::endl;
    map->SetLayerVisible("visibility shared");
    if(!frames.Settle() || !peerFrames.Settle()) return false;
    check(business->IsVisible() && peerBusiness->IsVisible() && peerExternal->getVisible() &&
        ReadMapState(other).node == peerState.node,"migrated toggle must agree with direct layer state and isolate the peer");
    check(map->RemoveLayer(business) && !business && other->RemoveLayer(peerBusiness) && !peerBusiness,
        "remove test business visibility layers");
    peerState.node->getMap()->removeLayer(peerExternal.get());
    return frames.Settle() && peerFrames.Settle() && passed;
}

bool TestRetiredMapQuota(QOpenGLContext& shared,const QString& directory)
{
    bool passed = true;
    const auto check = [&passed](bool value,const char* message) {
        if(!value) { passed = false; std::cerr << "FAIL: " << message << std::endl; }
        return value;
    };
    CSceneGraphManager manager;
    auto first = manager.CreateSceneGraph(ISceneGraph::SCENEGRAPH_USER_EARTH);
    auto peer = manager.CreateSceneGraph(ISceneGraph::SCENEGRAPH_USER_EARTH);
    if(!check(first && peer,"create independent scenes for retired-map quota")) return false;
    MapFrames frames,peerFrames;
    if(!check(frames.Init(first,shared) && peerFrames.Init(peer,shared),"start retired-map quota scenes")) return false;
    std::vector<QString> paths,peerPaths;
    for(unsigned index = 0; index != 7; ++index)
    {
        paths.push_back(QDir(directory).filePath(QString("quota-%1.earth").arg(index)));
        peerPaths.push_back(QDir(directory).filePath(QString("peer-quota-%1.earth").arg(index)));
        if(!WriteEarth(paths.back(),false) || !WriteEarth(peerPaths.back(),false)) return false;
    }
    const auto request = [&](ISceneGraph* scene,const QString& path) {
        osg::observer_ptr<osgEarth::MapNode> result;
        if(check(scene->GetMap()->LoadUserMap(path.toStdString(),false,true),"accept distinct retired-quota map candidate"))
        {
            auto root = scene->ResouceLoader()->LoadNode(path.toStdString(),false,false);
            result = osgEarth::MapNode::findMapNode(root.get());
        }
        return result;
    };
    auto initial = request(first,paths[0]);
    auto peerInitial = request(peer,peerPaths[0]);
    if(!check(initial.valid() && peerInitial.valid() && frames.Settle() && peerFrames.Settle(),
        "publish initial isolated quota maps")) return false;
    struct BusyJob
    {
        std::shared_ptr<QSemaphore> started{std::make_shared<QSemaphore>()};
        std::shared_ptr<QSemaphore> release{std::make_shared<QSemaphore>()};
        std::shared_ptr<QSemaphore> finished{std::make_shared<QSemaphore>()};
        bool released{false};
        BusyJob()
        {
            osgEarth::Threading::Job job;
            job.setArena("oe.rex.createchild");
            job.dispatch([start=started,unblock=release,done=finished](osgEarth::Threading::Cancelable*) {
                start->release();
                if(!unblock->tryAcquire(1,120000)) MapTimeout("release bounded retired-map quota worker");
                done->release();
            });
            WaitMap(*started,"start retired-map quota worker");
        }
        void Release()
        {
            if(!released) { released = true; release->release(); WaitMap(*finished,"finish retired-map quota worker"); }
        }
        ~BusyJob() { Release(); }
    } busy;
    std::vector<osg::observer_ptr<osgEarth::MapNode>> retired;
    osg::observer_ptr<osgEarth::MapNode> active,peerActive;
    // Fill one scene first: the second scene must still have all four slots available.
    for(unsigned sceneIndex = 0; sceneIndex != 2; ++sceneIndex)
    {
        auto scene = sceneIndex == 0 ? first : peer;
        auto& selectedFrames = sceneIndex == 0 ? frames : peerFrames;
        const auto& selectedPaths = sceneIndex == 0 ? paths : peerPaths;
        for(unsigned index = 1; index != 5; ++index)
        {
            retired.emplace_back(ReadMapState(scene->GetMap()).node.get());
            auto candidate = request(scene,selectedPaths[index]);
            if(!selectedFrames.Settle()) return false;
            check(candidate.valid() && ReadMapState(scene->GetMap()).node.get() == candidate.get(),
                "each scene must independently commit four retired maps while the global SDK worker is busy");
        }
    }
    active = ReadMapState(first->GetMap()).node.get();
    peerActive = ReadMapState(peer->GetMap()).node.get();
    std::vector<osg::observer_ptr<osgEarth::MapNode>> superseded;
    unsigned peakInFlight=0;
    for(unsigned index=0; index!=10; ++index)
    {
        const auto path=QDir(directory).filePath(QString("unmounted-candidate-%1.earth").arg(index));
        if(!WriteEarth(path,false)) return false;
        superseded.push_back(request(first,path));
        const auto alive=static_cast<unsigned>(std::count_if(superseded.begin(),superseded.end(),
            [](const auto& node) { return node.valid(); }));
        peakInFlight=std::max(peakInFlight,alive);
        check(alive==1,"replaced unmounted candidates must release without explicit cache collection even while REX is busy");
    }
    std::cout << "NodeFrame candidate peak in flight: " << peakInFlight << std::endl;
    auto discarded = request(first,paths[5]);
    check(std::none_of(superseded.begin(),superseded.end(),[](const auto& node) { return node.valid(); }),
        "all superseded unmounted candidates must expire before any manual ClearNoUse call");
    auto latest = request(first,paths[6]);
    check(!first->GetMap()->LoadUserMap(QDir(directory).filePath("quota-missing.earth").toStdString(),false,true),
        "failed quota request must preserve the last valid candidate");
    request(peer,peerPaths[5]);
    if(!frames.Settle() || !peerFrames.Settle()) return false;
    check(ReadMapState(first->GetMap()).node.get() == active.get() &&
        ReadMapState(peer->GetMap()).node.get() == peerActive.get(),
        "a fifth retired map must defer publication independently in both scenes");
    {
        auto cached = peer->ResouceLoader()->LoadNode(peerPaths[4].toStdString(),false,false);
        if(!check(osgEarth::MapNode::findMapNode(cached.get()) == peerActive.get(),
            "cancel quota candidate using the verified same current cached map instance")) return false;
        check(peer->GetMap()->LoadUserMap(peerPaths[4].toStdString(),false,false),
            "cancel a deferred candidate by requesting the already published map instance");
    }
    first->GetPlot()->FreeNoUseSceneNode();
    peer->GetPlot()->FreeNoUseSceneNode();
    check(std::all_of(retired.begin(),retired.end(),[](const auto& node) { return node.valid(); }),
        "busy SDK worker must keep all four retired maps in each scene alive despite cache cleanup");
    busy.Release();
    const auto metrics = osgEarth::Threading::JobArena::get("oe.rex.createchild")->metrics();
    QElapsedTimer recovery;
    recovery.start();
    // Our released job is only one REX worker. Do not keep posting frames that
    // create more tile jobs while waiting for the actual global arena to drain.
    while((metrics->numJobsPending.load() != 0 || metrics->numJobsRunning.load() != 0) &&
        recovery.elapsed() < 10000) QThread::msleep(5);
    const bool idle = metrics->numJobsPending.load() == 0 && metrics->numJobsRunning.load() == 0;
    bool reclaimed = false;
    do
    {
        // FreeNoUseSceneNode reaches this same cache cleanup synchronously on
        // the factory's owner thread. Use its public cache entry directly here
        // to isolate asynchronous retirement from factory collection timing.
        first->ResouceLoader()->ClearNoUse();
        peer->ResouceLoader()->ClearNoUse();
        reclaimed = std::all_of(retired.begin(),retired.end(),[](const auto& node) { return !node.valid(); });
        if(!reclaimed) QThread::msleep(5);
    } while(idle && !reclaimed && recovery.elapsed() < 10000);
    check(idle,"global SDK pending and running jobs must drain before quota recovery verification");
    check(reclaimed,"retired maps must be reclaimed after SDK idle without another map-switch request");
    if(idle && reclaimed && (!frames.Settle() || !peerFrames.Settle())) return false;
    first->ResouceLoader()->ClearNoUse();
    peer->ResouceLoader()->ClearNoUse();
    if(!idle || !reclaimed || ReadMapState(first->GetMap()).node.get() != latest.get() || discarded.valid())
    {
        std::cerr << "quota recovery elapsedMs=" << recovery.elapsed() << " pending=" << metrics->numJobsPending.load()
                  << " running=" << metrics->numJobsRunning.load() << " retiredValid="
                  << std::count_if(retired.begin(),retired.end(),[](const auto& node) { return node.valid(); })
                  << " latestPublished=" << (ReadMapState(first->GetMap()).node.get() == latest.get())
                  << " latestValid=" << latest.valid() << " discardedValid=" << discarded.valid() << std::endl;
        for(unsigned index = 0; index != retired.size(); ++index)
        {
            osg::ref_ptr<osgEarth::MapNode> held;
            if(retired[index].lock(held))
                std::cerr << "quota retired index=" << index << " refsWithoutDiagnostic=" << held->referenceCount()-1 << std::endl;
        }
    }
    check(latest.valid() && ReadMapState(first->GetMap()).node.get() == latest.get() && !discarded.valid(),
        "safe capacity must publish only the latest valid deferred candidate and discard superseded requests");
    check(ReadMapState(peer->GetMap()).node.get() == peerActive.get(),
        "canceling a saturated peer candidate must survive release without publishing the canceled map");
    return TestLayerVisibility(first,peer,frames,peerFrames,directory) && passed;
}
}

bool TestMapSwitch()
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

    MapDirectory restore;
    const QString runtime = qEnvironmentVariable("NODEFRAME_MAP_RUNTIME");
    if(!expect(QDir::isAbsolutePath(runtime) &&
        QFileInfo(QDir(runtime).filePath("Plotd.dll")).isFile() &&
        QFileInfo(QDir(runtime).filePath("Toold.dll")).isFile() &&
        QFileInfo(QDir(runtime).filePath("Data/Earth/Projected.earth")).isFile() &&
        QFileInfo(QDir(runtime).filePath("Data/Earth/Geocentric.earth")).isFile() &&
        QDir::setCurrent(runtime),"enter complete absolute map runtime directory"))
    {
        return false;
    }

    QOpenGLContext shared;
    QOffscreenSurface surface;
    if(!expect(shared.create() && shared.isValid(),"create map sharing context"))
    {
        return false;
    }
    surface.setFormat(shared.format());
    surface.create();
    if(!expect(surface.isValid() && shared.makeCurrent(&surface),
        "make map sharing surface current"))
    {
        return false;
    }
    const bool supported = QOpenGLFramebufferObject::hasOpenGLFramebufferObjects();
    shared.doneCurrent();
    if(!expect(supported,"map runtime requires real framebuffer objects"))
    {
        return false;
    }
    if(!expect(TestPlanetLodPixels(shared,surface),
        "real planetary LOD point and sphere pixel regression"))
    {
        shared.doneCurrent();
        return false;
    }
    shared.doneCurrent();

    if(!expect(TestSatelliteOrbitPixels(shared,surface),
        "real satellite full-day orbit interpolation and pixel regression"))
    {
        shared.doneCurrent();
        return false;
    }
    shared.doneCurrent();

    QTemporaryDir temporary;
    if(!expect(temporary.isValid(),"create local user-map fixture directory"))
    {
        return false;
    }
    const QString retryPath = temporary.filePath("retry.earth");
    const QString secondPath = temporary.filePath("second.earth");

    {
        CSceneGraphManager manager;
        ISceneGraph* first = manager.CreateSceneGraph(ISceneGraph::SCENEGRAPH_2D);
        ISceneGraph* second = manager.CreateSceneGraph(ISceneGraph::SCENEGRAPH_3D);
        if(!expect(first && second && first->GetMap() && second->GetMap(),
            "create independent real 2D and 3D scenes"))
        {
            return false;
        }
        IMap* map = first->GetMap();
        IMap* other = second->GetMap();
        if(!expect(ValidMap(map,MAP_2D,false) && ValidMap(other,MAP_3D,true),
            "default maps must be queryable before Run"))
        {
            return false;
        }
        const auto otherInitial = ReadMapState(other);
        expect(TestMapSubscriptions(map),"real map subscription replacement");
        IMapLayer* layer = map->CreateLayer("NodeFrame migration");
        // Plugins 先加载硬链接别名，再按此顺序在两个地图场景创建位置节点，
        // 覆盖 Qt 复用库对象后 fileName 别名变化引起的跨场景误判。
        auto location = dynamic_cast<IMapLocation*>(
            first->GetPlot()->CreateSceneNode("IMapLocation"));
        if(!expect(layer && location,"create real map layer and location on owner thread"))
        {
            return false;
        }
        ScenePos position;
        position.dX = 30.0;
        position.dY = 20.0;
        position.dZ = 1000.0;
        location->SetGeoPos(position);
        auto foreignLocation = dynamic_cast<IMapLocation*>(
            second->GetPlot()->CreateSceneNode("IMapLocation"));
        if(!expect(foreignLocation != nullptr,
            "create real location belonging to the other scene"))
        {
            return false;
        }
        auto temporaryGroup = first->GetPlot()->CreateSceneGroup(STANDARD_GROUP);
        if(!expect(temporaryGroup != nullptr,"create same-scene location attachment"))
            return false;
        location->SetSceneNode(temporaryGroup);
        expect(location->SceneNode() == temporaryGroup,
            "map location must retain its same-scene attachment");
        location->SetSceneNode(foreignLocation);
        expect(location->SceneNode() == temporaryGroup,
            "foreign location attachment request must preserve the existing same-scene node");
        location->SetSceneNode(nullptr);
        expect(location->SceneNode() == nullptr,
            "explicit location detachment must clear the public scene-node query");
        expect(layer->AddSceneNode(foreignLocation) == 0,
            "map layer must reject a location belonging to another scene");
        const auto locationID = layer->AddSceneNode(location);
        expect(locationID != 0,"map layer must register its own scene location");
        expect(layer->AddSceneNode(location) == locationID,
            "repeated location insertion must return the original ID");
        const auto layersBeforeSatellite = SatelliteLayers(map);
        auto satellite = dynamic_cast<ISatellite*>(
            first->GetPlot()->CreateSceneNode("ISatellite"));
        if(!expect(satellite && map->AddSceneNode(satellite),
            "create and retain satellite after initial map publication"))
        {
            return false;
        }
        std::vector<double> times{60000.0,60000.001,60000.002};
        std::vector<Math::CVector> orbit(3);
        for(unsigned i = 0; i != orbit.size(); ++i)
        {
            orbit[i].Resize(6);
            for(unsigned component = 0; component != 6; ++component)
            {
                orbit[i](component) = 0.0;
            }
            orbit[i](0) = 7000000.0;
            orbit[i](1) = 1000.0 * i;
            orbit[i](4) = 7500.0;
        }
        satellite->SetJ2000Oribit(times,orbit);

        MapFrames firstFrames;
        MapFrames secondFrames;
        osg::ref_ptr<osgEarth::ModelLayer> preFrameLayer = new osgEarth::ModelLayer;
        preFrameLayer->setName("visibility before first frame");
        preFrameLayer->setNode(new osg::Group);
        ReadMapState(map).node->getMap()->addLayer(preFrameLayer.get());
        map->SetLayerVisible("visibility before first frame",false);
        if(!expect(firstFrames.Init(first,shared) && secondFrames.Init(second,shared) &&
            firstFrames.Settle() && secondFrames.Settle(),
            "initialize both scenes and execute real OSG update frames"))
        {
            return false;
        }
        expect(!preFrameLayer->getVisible(),"visibility requested on a default map before its first frame must not be lost");
        ReadMapState(map).node->getMap()->removeLayer(preFrameLayer.get());
        expect(TestTrackingLifecycle(first,second,firstFrames),"real viewport tracking lifecycle");
        // 用户地图不能通过 ChangeMapType 返回默认图；使用独立场景保留原用例基准。
        ISceneGraph* viewportScene = manager.CreateSceneGraph(ISceneGraph::SCENEGRAPH_2D);
        if(!expect(viewportScene && ValidMap(viewportScene->GetMap(),MAP_2D,false),
            "create independent default-map scene for reattachment and viewport lifecycle"))
            return false;
        {
            MapFrames viewportFrames;
            if(!expect(viewportFrames.Init(viewportScene,shared) && viewportFrames.Settle(),
                "initialize independent viewport regression scene")) return false;
            expect(TestCoverImageFrame(viewportScene,viewportFrames),"real cover-image frame snapshots and endpoint colors");
            expect(TestMapMouseFrames(viewportScene,viewportFrames,temporary.path()),"real frame-batched map mouse coordinates");
            expect(TestMapReattachmentAndViewports(viewportScene,second,viewportFrames,
                secondFrames,shared,temporary.path()),"real detached map-node and multi-viewport lifecycle");
        }
        expect(manager.DeleteSceneGraph(viewportScene) && !viewportScene,
            "delete independent viewport scene after its frame connections are released");
        MapObserver observer(map);
        MapObserver otherObserver(other);
        osg::ref_ptr<osg::Node> locationNode =
            location->AsOsgSceneNode()->GetOsgNode();
        osg::ref_ptr<osg::Node> satelliteNode =
            satellite->AsOsgSceneNode()->GetRealNode();
        osg::ref_ptr<osg::Node> satelliteRoot =
            satellite->AsOsgSceneNode()->GetOsgNode();
        if(!expect(locationNode.valid() && satelliteNode.valid() &&
            satelliteRoot.valid() && satelliteRoot->asGroup(),
            "map location and satellite must expose real OSG nodes"))
        {
            return false;
        }
        const auto satelliteLayers = SatelliteLayers(map);
        expect(layersBeforeSatellite.empty() && satelliteLayers.size() == 1,
            "satellite must add exactly one real independent model layer");
        const auto contentsBeforeOrbit = LayerContents(satelliteLayers);
        // 输入只在所属线程调用，二维轨迹通过真实 OSG 帧接入图层。
        satellite->SetECFOribit(orbit);
        satellite->UpdateData(60000.001);
        if(!expect(firstFrames.Settle(),"attach actual ECF orbit to satellite layer"))
        {
            return false;
        }
        const auto orbitContents = LayerContents(satelliteLayers);
        expect(SatelliteLayers(map) == satelliteLayers &&
            orbitContents.size() > contentsBeforeOrbit.size(),
            "ECF orbit must add actual nodes without adding another model layer");
        satellite->SetECFOribit(orbit);
        if(!expect(firstFrames.Settle(),"repeat ECF orbit input"))
        {
            return false;
        }
        expect(LayerContents(satelliteLayers) == orbitContents,
            "repeated ECF input must reuse existing orbit nodes");
        std::set<osg::Node*> planeRepresentations;
        for(auto node : satelliteLayers)
        {
            const auto visible = VisibleChildren(node);
            planeRepresentations.insert(visible.begin(),visible.end());
        }
        expect(planeRepresentations.size() == 2,
            "valid ECF position and orbit must both be visible in the 2D satellite layer");
        const auto checkSatellite = [&](bool threeDimensional) {
            const auto visible = VisibleChildren(satelliteRoot.get());
            expect(threeDimensional ? visible.size() == 2 : visible.empty(),
                "satellite model group and J2000 orbit visibility must match map dimension");
            std::set<osg::Node*> visibleRepresentations;
            for(auto node : satelliteLayers)
            {
                const auto roots = VisibleChildren(node);
                visibleRepresentations.insert(roots.begin(),roots.end());
            }
            expect(threeDimensional ? visibleRepresentations.empty() :
                visibleRepresentations == planeRepresentations,
                "existing 2D satellite position and orbit must follow the actual map dimension");
            expect(SatelliteLayers(map) == satelliteLayers &&
                LayerContents(satelliteLayers) == orbitContents,
                "map switches must migrate the same satellite layer and orbit nodes");
            FindMapNode attached(satelliteNode.get());
            map->AsOsgSceneNode()->GetRealNode()->accept(attached);
            expect(attached.found,
                "satellite program node must remain attached to the actual map group");
        };
        const auto plane = ReadMapState(map);
        FindMapNode initialLocation(locationNode.get());
        plane.node->accept(initialLocation);
        const auto planeChildren = VisibleChildren(satelliteRoot.get());
        checkSatellite(false);
        expect(initialLocation.found,"initial layer must contain the actual location");

        satellite->SetVisible(false);
        if(!expect(firstFrames.Settle(),"hide entire satellite in 2D"))
        {
            return false;
        }
        expect(VisibleChildren(satelliteRoot.get()).empty(),
            "hidden satellite must not expose its 3D children");
        for(auto node : satelliteLayers)
        {
            expect(VisibleChildren(node).empty(),
                "hiding satellite must hide both its 2D position and orbit");
        }
        satellite->SetVisible(true);
        if(!expect(firstFrames.Settle(),"restore entire satellite in 2D"))
        {
            return false;
        }
        checkSatellite(false);

        map->ChangeMapType(MAP_3D);
        expect(map->GetMapType() == MAP_2D &&
            ReadMapState(map).node == plane.node && observer.types.empty(),
            "requested map type must remain unpublished before its frame");
        if(!expect(firstFrames.Settle(),"commit 2D to 3D and migrate OSG children"))
        {
            return false;
        }
        expect(ValidMap(map,MAP_3D,true) &&
            observer.types == std::vector<MapType>{MAP_3D} && observer.consistent,
            "3D notification must observe the already published complete state");
        const auto globe = ReadMapState(map);
        FindMapNode globeLocation(locationNode.get());
        globe.node->accept(globeLocation);
        expect(globeLocation.found && initialLocation.matrix != globeLocation.matrix,
            "existing map location must migrate and change its actual world transform");
        const auto globeChildren = VisibleChildren(satelliteRoot.get());
        expect(globeChildren != planeChildren,
            "existing satellite must expose its model group and orbit in 3D");
        checkSatellite(true);

        map->ChangeMapType(MAP_2D);
        if(!expect(firstFrames.Settle(),"commit 3D to 2D"))
        {
            return false;
        }
        expect(ValidMap(map,MAP_2D,false) &&
            observer.types == std::vector<MapType>({MAP_3D,MAP_2D}) &&
            observer.consistent,"return to 2D must notify exactly once");
        FindMapNode returnedLocation(locationNode.get());
        ReadMapState(map).node->accept(returnedLocation);
        expect(returnedLocation.found &&
            returnedLocation.matrix == initialLocation.matrix,
            "returning to 2D must retain the layer location and restore its transform");
        expect(VisibleChildren(satelliteRoot.get()) == planeChildren,
            "returning to 2D must hide the existing model group and orbit");
        checkSatellite(false);

        const auto beforeCancel = ReadMapState(map);
        const auto notifications = observer.types.size();
        map->ChangeMapType(MAP_3D);
        map->ChangeMapType(MAP_2D);
        if(!expect(firstFrames.Settle(),"same-frame A to B to A cancellation"))
        {
            return false;
        }
        expect(ReadMapState(map).node == beforeCancel.node &&
            map->GetMapType() == MAP_2D && observer.types.size() == notifications,
            "same-frame cancellation must preserve map identity without notification");
        checkSatellite(false);

        expect(!map->LoadUserMap(retryPath.toStdString(),false,true),
            "missing user map must fail synchronously");
        if(!expect(firstFrames.Settle(),"frame after rejected user map"))
        {
            return false;
        }
        const auto afterFailure = ReadMapState(map);
        expect(afterFailure.type == beforeCancel.type &&
            afterFailure.node == beforeCancel.node &&
            afterFailure.srs == beforeCancel.srs &&
            afterFailure.terrain == beforeCancel.terrain &&
            observer.types.size() == notifications,
            "failed switch must preserve all published strong references and emit nothing");
        checkSatellite(false);

        if(!expect(WriteEarth(retryPath,true) &&
            map->LoadUserMap(retryPath.toStdString(),false,true),
            "repair the same failed path and accept its retry"))
        {
            return false;
        }
        expect(ReadMapState(map).node == beforeCancel.node &&
            observer.types.size() == notifications,
            "successful user-map loading must wait for the next frame");
        if(!expect(firstFrames.Settle(),"publish repaired geocentric user map"))
        {
            return false;
        }
        expect(ValidMap(map,MAP_USER,true) &&
            observer.types.size() == notifications + 1 &&
            observer.types.back() == MAP_USER && observer.consistent,
            "geocentric user map must retain MAP_USER and report its actual dimension");
        expect(VisibleChildren(satelliteRoot.get()) == globeChildren,
            "geocentric MAP_USER must show the same prebuilt 3D satellite nodes");
        checkSatellite(true);
        const auto firstUser = ReadMapState(map);
        auto viewport = first->GetMainWindow()->GetMainViewPoint();
        auto osgViewport = viewport ? viewport->AsOsgViewPoint() : nullptr;
        osg::ref_ptr<osgViewer::View> previousView =
            osgViewport ? osgViewport->GetOsgView() : nullptr;
        // 保留旧操作器，避免释放后地址复用使身份比较失真。
        osg::ref_ptr<osgGA::CameraManipulator> previousManipulator =
            previousView ? previousView->getCameraManipulator() : nullptr;
        if(!expect(previousManipulator.valid(),
            "user globe viewport must have a real camera manipulator"))
        {
            return false;
        }
        if(!expect(WriteEarth(secondPath,true) &&
            map->LoadUserMap(secondPath.toStdString(),false,true) &&
            firstFrames.Settle(),"replace user map with another map of the same dimension"))
        {
            return false;
        }
        expect(ValidMap(map,MAP_USER,true) &&
            ReadMapState(map).node != firstUser.node &&
            observer.types.size() == notifications + 2 && observer.consistent,
            "same-type user replacement must publish a new node and notify once");
        viewport = first->GetMainWindow()->GetMainViewPoint();
        osgViewport = viewport ? viewport->AsOsgViewPoint() : nullptr;
        osg::ref_ptr<osgViewer::View> currentView =
            osgViewport ? osgViewport->GetOsgView() : nullptr;
        expect(currentView.valid() && currentView->getCameraManipulator() &&
            currentView->getCameraManipulator() != previousManipulator.get(),
            "same-projection user replacement must rebind the real viewport manipulator");
        expect(VisibleChildren(satelliteRoot.get()) == globeChildren,
            "same-projection user replacement must preserve visible satellite node identities");
        checkSatellite(true);
        FindMapNode userLocation(locationNode.get());
        ReadMapState(map).node->accept(userLocation);
        expect(userLocation.found,"custom layer must survive same-type user-map replacement");
        if(!expect(WriteEarth(retryPath,false) &&
            map->LoadUserMap(retryPath.toStdString(),false,true) &&
            firstFrames.Settle(),"replace user globe with projected user map"))
        {
            return false;
        }
        expect(ValidMap(map,MAP_USER,false) &&
            observer.types.size() == notifications + 3 && observer.consistent,
            "projected user map must retain MAP_USER and expose 2D dimension");
        expect(VisibleChildren(satelliteRoot.get()) == planeChildren,
            "satellite dimension must follow projected MAP_USER state");
        checkSatellite(false);
        expect(secondFrames.Settle() && ValidMap(other,MAP_3D,true) &&
            ReadMapState(other).node == otherInitial.node &&
            ReadMapState(other).srs == otherInitial.srs &&
            ReadMapState(other).terrain == otherInitial.terrain &&
            otherObserver.types.empty(),
            "switching one scene must leave the other scene completely unchanged");

        const auto beforeReplacement = map->GetMapLayers();
        auto retiredSatellite = first->GetPlot()->CreateSceneNode("ISatellite");
        if(!expect(retiredSatellite != nullptr,"create satellite for layer identity regression"))
            return false;
        auto satelliteLifetime = retiredSatellite->AsOsgSceneNode()->GetLifetime();
        const auto withSatellite = map->GetMapLayers();
        std::string removedName;
        for(const auto& name : withSatellite)
            if(std::find(beforeReplacement.begin(),beforeReplacement.end(),name) ==
                beforeReplacement.end()) removedName = name;
        if(!expect(!removedName.empty() && map->RemoveLayer(removedName),
            "externally remove the actual satellite-owned layer")) return false;
        IMapLayer* replacementLayer = map->CreateLayer(removedName);
        expect(replacementLayer != nullptr,"recreate a distinct layer under the same name");
        // 工厂先撤销卫星持续帧，再执行其解绑；不在旧裸图层失效后触发业务帧。
        for(unsigned i = 0; i != 6; ++i) first->GetPlot()->FreeNoUseSceneNode();
        expect(satelliteLifetime.expired(),"factory must retire the unparented satellite");
        const auto afterRetirement = map->GetMapLayers();
        expect(std::find(afterRetirement.begin(),afterRetirement.end(),removedName) !=
            afterRetirement.end(),"satellite retirement must preserve a replacement layer with the same name");
        expect(firstFrames.Settle(),"render after satellite layer replacement and retirement");
    }

    expect(TestRetiredMapQuota(shared,temporary.path()),"retired-map quota and named layer visibility");
    osg::observer_ptr<osgEarth::MapNode> closingMap;
    QElapsedTimer closeElapsed;
    const auto jobStarted = std::make_shared<QSemaphore>();
    const auto jobRelease = std::make_shared<QSemaphore>();
    const auto jobFinished = std::make_shared<QSemaphore>();
    {
        CSceneGraphManager manager;
        ISceneGraph* scene = manager.CreateSceneGraph(ISceneGraph::SCENEGRAPH_USER_EARTH);
        if(!expect(scene && scene->GetMap(),"rebuild an initially empty user-map scene"))
        {
            return false;
        }
        IMap* map = scene->GetMap();
        const auto empty = ReadMapState(map);
        expect(map->GetMapType() == MAP_USER && empty.type == MAP_USER &&
            !empty.node && !empty.srs && !empty.terrain && !empty.Is3D(),
            "new user-earth scene must expose an empty independent map state");
        // 无地图时先创建图层和节点，第一张地图生效后沿用原对象。
        IMapLayer* pendingLayer = map->CreateLayer("pending");
        auto pendingLocation = dynamic_cast<IMapLocation*>(
            scene->GetPlot()->CreateSceneNode("IMapLocation"));
        if(!expect(pendingLayer && pendingLocation,
            "create pending layer and location before loading the first map"))
        {
            return false;
        }
        ScenePos pendingPosition;
        pendingPosition.dX = 30.0;
        pendingPosition.dY = 20.0;
        pendingPosition.dZ = 1000.0;
        pendingLocation->SetGeoPos(pendingPosition);
        pendingLayer->AddSceneNode(pendingLocation);
        osg::ref_ptr<osg::Node> pendingNode =
            pendingLocation->AsOsgSceneNode()->GetRealNode();
        if(!expect(pendingNode.valid(),"pending location must expose its actual OSG node"))
        {
            return false;
        }
        MapFrames frames;
        if(!expect(frames.Init(scene,shared) && frames.Settle(),
            "render rebuilt initially empty scene with pending layer"))
        {
            return false;
        }
        MapObserver observer(map);
        if(!expect(map->LoadUserMap(retryPath.toStdString(),false,true),
            "accept first map in rebuilt user-earth scene"))
        {
            return false;
        }
        expect(!ReadMapState(map).node && observer.types.empty(),
            "first user map must also remain pending until a render frame");
        if(!expect(frames.Settle(),"publish first user map after scene recreation"))
        {
            return false;
        }
        expect(ValidMap(map,MAP_USER,false) &&
            observer.types == std::vector<MapType>{MAP_USER} && observer.consistent,
            "rebuilt scene must publish and notify its first user map exactly once");
        const auto published = ReadMapState(map);
        if(!expect(published.node.valid(),"first user map must expose its published node"))
        {
            return false;
        }
        FindMapNode pendingAttached(pendingNode.get());
        published.node->accept(pendingAttached);
        expect(pendingAttached.found,
            "first user map must attach the original pending location node");
        const auto publishedLayers = map->GetMapLayers();
        expect(std::count(publishedLayers.begin(),publishedLayers.end(),"pending") == 1,
            "pending layer must appear exactly once after first map publication");
        if(!expect(map->RemoveLayer("pending"),"remove the published pending layer") ||
            !expect(frames.Settle(),"render pending layer removal"))
        {
            return false;
        }
        FindMapNode pendingRemoved(pendingNode.get());
        map->AsOsgSceneNode()->GetRealNode()->accept(pendingRemoved);
        expect(!pendingRemoved.found,
            "removed pending location must be detached from the actual map graph");
        const auto remainingLayers = map->GetMapLayers();
        expect(std::count(remainingLayers.begin(),remainingLayers.end(),"pending") == 0,
            "removed pending layer must leave no residual layer name");

        // 只观察地图；局部快照和观察者中的强引用先于管理器析构释放。
        closingMap = published.node.get();
        osgEarth::Threading::Job job;
        job.setArena("oe.rex.createchild");
        job.dispatch([jobStarted,jobRelease,jobFinished](osgEarth::Threading::Cancelable*) {
            jobStarted->release();
            if(!jobRelease->tryAcquire(1,15000))
            {
                MapTimeout("release SDK createchild worker during scene shutdown");
            }
            jobFinished->release();
        });
        WaitMap(*jobStarted,"enter SDK createchild worker before scene shutdown");
        // 工作线程保持忙碌，关闭不得再同步等待旧的两秒超时。
        closeElapsed.start();
    }
    expect(closeElapsed.elapsed() < 1800,"busy-map shutdown must return without the former two-second synchronous wait");
    expect(closingMap.valid(),
        "scene shutdown must return while the busy SDK worker keeps its map alive");
    jobRelease->release();
    WaitMap(*jobFinished,"finish SDK createchild worker after scene shutdown");
    QElapsedTimer released;
    released.start();
    while(closingMap.valid() && released.elapsed() < 10000)
    {
        QThread::msleep(1);
    }
    expect(!closingMap.valid(),
        "map must be released after the SDK worker finishes without leaking");
    if(passed)
    {
        std::cout << "NodeFrame Maps: PASS" << std::endl;
    }
    return passed;
}

bool TestPlugins()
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

    MapDirectory restore;
    const QString root = qEnvironmentVariable("NODEFRAME_PLUGIN_RUNTIME");
    if(!expect(QDir::isAbsolutePath(root) &&
        QDir(root).exists("no-tool") && QDir(root).exists("bad-tool"),
        "plugins require an absolute private runtime directory"))
    {
        return false;
    }

    QOpenGLContext shared;
    QOffscreenSurface surface;
    if(!expect(shared.create() && shared.isValid(),
        "create plugin sharing context"))
    {
        return false;
    }
    surface.setFormat(shared.format());
    surface.create();
    if(!expect(surface.isValid() && shared.makeCurrent(&surface),
        "make plugin sharing surface current"))
    {
        return false;
    }
    const bool supported = QOpenGLFramebufferObject::hasOpenGLFramebufferObjects();
    shared.doneCurrent();
    if(!expect(supported,"plugins require real framebuffer objects"))
    {
        return false;
    }

    CSceneGraphManager manager;
    if(!expect(QDir::setCurrent(root + "/no-tool"),
        "enter runtime without Toold.dll"))
    {
        return false;
    }
    ISceneGraph* rejected = manager.CreateSceneGraph(ISceneGraph::SCENEGRAPH_USER);
    if(!expect(!rejected,"missing Toold.dll must reject scene without PATH fallback") ||
        !expect(QDir::setCurrent(root + "/bad-tool"),
        "enter runtime with incorrect tool export"))
    {
        return false;
    }
    rejected = manager.CreateSceneGraph(ISceneGraph::SCENEGRAPH_USER);
    if(!expect(!rejected,"missing CreateToolSelector must reject scene") ||
        !expect(QDir::setCurrent(root),"enter complete plugin runtime"))
    {
        return false;
    }
    ISceneGraph* recovered = manager.CreateSceneGraph(ISceneGraph::SCENEGRAPH_USER);
    if(!expect(recovered && recovered->GetTool(),
        "same manager must recover after both tool loader failures"))
    {
        return false;
    }
    if(!expect(manager.DeleteSceneGraph(recovered) && !recovered,
        "delete recovered scene"))
    {
        return false;
    }

    const QString pending = root + "/MapPlugin/Plot/SceneShaped.dll.pending";
    const QString installed = root + "/MapPlugin/Plot/SceneShaped.dll";
    const QString mapShapePending = root + "/MapPlugin/Plot/MapShaped.dll.pending";
    const QString mapShapeInstalled = root + "/MapPlugin/Plot/MapShaped.dll";
    if(!expect(QFileInfo(pending).isFile() && !QFileInfo::exists(installed),
        "private SceneShape fixture must initially be pending"))
    {
        return false;
    }
    if(!expect(QFileInfo(mapShapePending).isFile() &&
        !QFileInfo::exists(mapShapeInstalled),
        "private MapShape fixture must initially be pending"))
    {
        return false;
    }
    ISceneGraph* first = manager.CreateSceneGraph(ISceneGraph::SCENEGRAPH_2D);
    if(!expect(first && first->GetMap() && first->GetTool(),
        "create 2D scene while required 3D sensor is missing"))
    {
        return false;
    }
    if(!expect(first->GetPlot() != nullptr,"2D plugin scene must expose real plot factory"))
    {
        return false;
    }
    // 比较同一张地图的图层，保留 earth 文件已有图层。
    const auto initialLayers = first->GetMap()->GetMapLayers();
    expect(first->GetPlot()->CreateSceneNode("ISatellite") == nullptr,
        "satellite creation must fail while SceneShape dependency is missing");
    expect(first->GetMap()->GetMapLayers() == initialLayers,
        "failed satellite creation without SceneShape must leave no residual layer");
    expect(first->GetPlot()->CreateSceneNode("ISpaceBackGround") != nullptr,
        "background must tolerate missing optional planet drawing nodes");
    rejected = manager.CreateSceneGraph(ISceneGraph::SCENEGRAPH_3D);
    if(!expect(!rejected,"missing IEllipsoidSensor must reject new 3D scene"))
    {
        return false;
    }

    {
        MapDirectory restoreDependencyDirectory;
        const QString shapeRoot = root + "/mapshape-only";
        const QString shapePlot = shapeRoot + "/MapPlugin/Plot/";
        if(!expect(QDir::setCurrent(shapeRoot),"enter MapShape-only dependency runtime"))
        {
            return false;
        }
        ISceneGraph* dependencyScene = manager.CreateSceneGraph(ISceneGraph::SCENEGRAPH_2D);
        if(!expect(dependencyScene && dependencyScene->GetMap() && dependencyScene->GetPlot(),
            "create real MapShape-only scene"))
        {
            return false;
        }
        const QString mapLibraryPath = shapePlot + "MapShapeDependencyd.dll";
        QLibrary mapLibrary(mapLibraryPath);
        const auto create = mapLibrary.resolve("CreateNode");
        if(!expect(create != nullptr,"load real MapShape factory from dependency fixture"))
        {
            return false;
        }
#ifdef Q_OS_WIN
        HMODULE module = nullptr;
        wchar_t loadedPath[32768]{};
        const bool located = GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
            GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCWSTR>(create),&module) &&
            GetModuleFileNameW(module,loadedPath,32768) != 0;
        const QString actualPath = QString::fromWCharArray(loadedPath);
        const QString expectedPath = QDir::cleanPath(QDir::fromNativeSeparators(
            QFileInfo(mapLibraryPath).absoluteFilePath()));
        const QString normalizedActual = QDir::cleanPath(QDir::fromNativeSeparators(
            QFileInfo(actualPath).absoluteFilePath()));
        std::cout << "NodeFrame MapShape dependency DLL actual: "
                  << actualPath.toStdString() << " expected: "
                  << expectedPath.toStdString() << std::endl;
        const bool sameLibrary = located && QString::compare(normalizedActual,
            expectedPath,Qt::CaseInsensitive) == 0;
        if(!expect(sameLibrary,
            "MapShape export must belong to the absolute private fixture DLL"))
        {
            return false;
        }
#endif
        auto plot = dependencyScene->GetPlot();
        auto map = dependencyScene->GetMap();
        auto location = dynamic_cast<IMapLocation*>(plot->CreateSceneNode("IMapLocation"));
        if(!expect(location && location->GetBoundSceneGraph() == dependencyScene,
            "IMapLocation must prove real MapShape is available without SceneShape") ||
            !expect(!QFileInfo::exists(shapePlot + "SceneShapeDependencyd.dll"),
            "SceneShape dependency must be absent before four geometry failures"))
        {
            return false;
        }
        const auto layers = map->GetMapLayers();
        // 即使旧实现交回半初始化对象，也只检查返回值，不调用其绘制 setter。
        for(const char* type : {"IMapPoint","IMapLine","IMapPolygon","IMapPolygon3D"})
        {
            expect(plot->CreateSceneNode(type) == nullptr,
                "missing SceneShape must reject MapShape geometry instead of a partial node");
            expect(map->GetMapLayers() == layers,
                "failed MapShape geometry must leave map layers unchanged");
        }
        const auto exerciseConsumers = [&](bool available) {
            ScenePos start;
            start.dX = 121;
            start.dY = 25;
            ScenePos finish = start;
            finish.dX = 122;
            finish.dY = 26;
            SceneColor color;
            color.fR = .25f;
            color.fG = .5f;
            color.fB = .75f;
            CMapArc arc(dependencyScene);
            CMapCircle circle(dependencyScene);
            CMapRectange rectangle(dependencyScene);
            CMapExternLine externalLine(dependencyScene);
            CPlaceNode place(dependencyScene);
            arc.SetCenter(start);
            arc.SetAngle(0,180);
            arc.SetRadius(1000);
            arc.SetFineness(24);
            arc.SetColor(color);
            circle.SetCenter(start);
            circle.SetRadius(1000);
            circle.SetFineness(24);
            circle.SetColor(color);
            rectangle.SetPos1(start);
            rectangle.SetPos2(finish);
            rectangle.SetColor(color);
            externalLine.SetColor(color);
            externalLine.SetLineWidth(3);
            externalLine.SetVisible(true);
            externalLine.SetTerrainType(IMapSceneNode::RELATIVE_TERRAIN);
            externalLine.SetTessellation(1000000);
            externalLine.SetMultPos({start,finish});
            externalLine.Update();
            const bool added = externalLine.AddPoint(2,start);
            const bool updated = externalLine.UpdatePoint(0,finish);
            const bool removed = externalLine.DelPoint(2);
            place.SetPos(start.dX,start.dY,100);
            place.SetText("dependency recovery");
            place.SetAttitude(SceneAttitude());
            place.SetColor(color);
            SceneImageSize size;
            size.unWidth = size.unHeight = 2;
            place.SetImageSize(size);
            QImage image(2,2,QImage::Format_RGBA8888);
            image.fill(Qt::red);
            place.SetQImage(image);
            place.SetCanPick(true);
            CSimpleLabel simpleLabel(dependencyScene);
            simpleLabel.setSimpleLabel("simple");
            simpleLabel.setComplexLabel("complex");
            simpleLabel.setColor(0x1234);
            simpleLabel.SetTarget(nullptr);
            simpleLabel.MouseMove(static_cast<MouseButtonMask>(0),1,2);
            simpleLabel.update();
            if(!available)
            {
                expect(!arc.GetMapSceneNode() && !circle.GetMapSceneNode() &&
                    !rectangle.GetMapSceneNode() && !externalLine.getNode() &&
                    !place.GetLocationNode() && !place.GetLabel() && !place.GetImage() &&
                    !simpleLabel.getNode() && !place.PickID() && !added && !updated && !removed &&
                    !simpleLabel.JudgeID(0,1),
                    "real wrappers must expose empty state and reject edits while SceneShape is missing");
            }
            else
            {
                auto arcNode = arc.GetMapSceneNode();
                auto circleNode = circle.GetMapSceneNode();
                auto rectangleNode = rectangle.GetMapSceneNode();
                auto lineNode = dynamic_cast<IMapLine*>(externalLine.getNode());
                expect(arcNode && arcNode->GetDrawLine() &&
                    arcNode->GetDrawLine()->GetCount() > 1 &&
                    circleNode && circleNode->GetDrawPolygon() &&
                    circleNode->GetDrawPolygon()->GetCount() == 25 &&
                    rectangleNode && rectangleNode->GetDrawPolygon() &&
                    rectangleNode->GetDrawPolygon()->GetCount() == 4 &&
                    lineNode && lineNode->GetDrawLine() &&
                    lineNode->GetDrawLine()->GetLineWidth() == 3 && added && updated && removed,
                    "reconstructed real ExternShape wrappers must create editable geometry after repair");
                expect(place.GetLocationNode() && place.GetLabel() && place.GetImage() &&
                    place.GetLabel()->Text() == "dependency recovery" &&
                    place.GetLocationNode()->GeoPos().dX == start.dX &&
                    simpleLabel.getNode() && simpleLabel.getNode()->SceneNode(),
                    "place and simple label must recover their real child nodes after repair");
            }
        };
        CPlotMap qmlPlot;
        qmlPlot.SetSceneGraph(dependencyScene);
        qmlPlot.PlotLine();
        exerciseConsumers(false);
        expect(map->GetMapLayers() == layers,
            "failed real QML plotting and wrapper setters must not leave empty or visible map layers");
        if(!expect(QFile::rename(shapePlot + "SceneShapeDependencyd.dll.pending",
            shapePlot + "SceneShapeDependencyd.dll"),"repair only private SceneShape dependency") ||
            !expect(QDir::setCurrent(root),"change cwd after dependency factory captured its path"))
        {
            return false;
        }
        auto point = dynamic_cast<IMapPoint*>(plot->CreateSceneNode("IMapPoint"));
        auto line = dynamic_cast<IMapLine*>(plot->CreateSceneNode("IMapLine"));
        auto polygon = dynamic_cast<IMapPolygon*>(plot->CreateSceneNode("IMapPolygon"));
        auto polygon3D = dynamic_cast<IMapPolygon3D*>(plot->CreateSceneNode("IMapPolygon3D"));
        expect(point && point->GetDrawPoint() && line && line->GetDrawLine() &&
            polygon && polygon->GetDrawPolygon() && polygon3D && polygon3D->GetDrawPolygon(),
            "same scene must retry all four geometries with usable draw objects after repair");
        {
            CPlaceNode optionalImage(dependencyScene);
            optionalImage.SetPos(121,25,100);
            optionalImage.SetText("label survives optional image failure");
            auto originalLocation = optionalImage.GetLocationNode();
            auto originalLabel = optionalImage.GetLabel();
            QImage image(2,2,QImage::Format_RGBA8888);
            image.fill(Qt::blue);
            optionalImage.SetQImage(image);
            expect(originalLocation && originalLabel &&
                originalLocation->GeoPos().dX == 121 &&
                originalLocation->GeoPos().dY == 25 &&
                originalLocation->GeoPos().dZ == 100 &&
                originalLabel->Text() == "label survives optional image failure" &&
                !optionalImage.GetImage(),
                "missing optional image plugin must preserve real place location and label");
            if(!expect(QFile::rename(shapePlot + "SceneImageDependencyd.dll.pending",
                shapePlot + "SceneImageDependencyd.dll"),"repair only private optional image plugin"))
            {
                return false;
            }
            optionalImage.SetQImage(image);
            expect(optionalImage.GetImage() &&
                optionalImage.GetLocationNode() == originalLocation &&
                optionalImage.GetLabel() == originalLabel &&
                originalLocation && originalLocation->GeoPos().dX == 121 &&
                originalLocation->GeoPos().dY == 25 && originalLocation->GeoPos().dZ == 100 &&
                originalLabel && originalLabel->Text() == "label survives optional image failure",
                "same place instance must retry optional image without replacing location or label");
        }
        exerciseConsumers(true);
        qmlPlot.PlotLine();
        auto plottedLayers = layers;
        plottedLayers.push_back("test");
        expect(map->GetMapLayers() == plottedLayers,
            "same real QML plotter must create its layer after dependencies are repaired");
        {
            MapFrames qmlFrames;
            if(!expect(qmlFrames.Init(dependencyScene,shared) && qmlFrames.Settle(),
                "render actual QML helper layer contents")) return false;
            IMapLayer* helperLayer = map->CreateLayer("test");
            expect(helperLayer && helperLayer->AddSceneNode(location),"add independent node to the QML helper's actual layer");
            if(!qmlFrames.Settle()) return false;
            FindMapNode beforeClear(nullptr);
            map->AsOsgSceneNode()->GetRealNode()->accept(beforeClear);
            qmlPlot.ClearLayer();
            qmlPlot.ClearLayer();
            if(!qmlFrames.Settle()) return false;
            FindMapNode afterClear(location->AsOsgSceneNode()->GetRealNode());
            map->AsOsgSceneNode()->GetRealNode()->accept(afterClear);
            expect(afterClear.found && afterClear.visited.size()<beforeClear.visited.size(),
                "repeated QML ClearLayer must remove its drawn nodes while preserving independent layer contents");
            qmlPlot.PlotLine();
            QTemporaryDir qmlMaps;
            const QString changed=qmlMaps.filePath("qml-layer.earth");
            if(!expect(qmlMaps.isValid() && WriteEarth(changed,false) &&
                map->LoadUserMap(changed.toStdString(),false,true) && qmlFrames.Settle(),
                "migrate QML helper's original layer before same-name replacement")) return false;
            if(!expect(map->RemoveLayer(helperLayer),"remove QML helper's original layer instance")) return false;
            helperLayer=map->CreateLayer("test");
            auto replacementNode=dynamic_cast<IMapLocation*>(plot->CreateSceneNode("IMapLocation"));
            if(!expect(helperLayer && replacementNode && helperLayer->AddSceneNode(replacementNode),
                "create distinct same-name layer with independent real node")) return false;
            qmlPlot.ClearLayer();
            qmlPlot.ClearLayer();
            if(!qmlFrames.Settle()) return false;
            FindMapNode preserved(replacementNode->AsOsgSceneNode()->GetRealNode());
            map->AsOsgSceneNode()->GetRealNode()->accept(preserved);
            expect(preserved.found,"stale QML helper cleanup must not clear a same-name replacement after map switching");
        }
        for(ISceneNode* node : {static_cast<ISceneNode*>(point),static_cast<ISceneNode*>(line),
            static_cast<ISceneNode*>(polygon),static_cast<ISceneNode*>(polygon3D)})
        {
            expect(node && node->GetBoundSceneGraph() == dependencyScene &&
                !first->GetMap()->AddSceneNode(node) && map->AddSceneNode(node),
                "recovered geometry must attach only to its own scene");
        }
        expect(first->GetPlot()->CreateSceneNode("IPoint") == nullptr &&
            first->GetMap()->GetMapLayers() == initialLayers,
            "repair in dependency scene must not repair or mutate the original missing-plugin scene");
        if(!expect(manager.DeleteSceneGraph(dependencyScene) && !dependencyScene,
            "delete private dependency scene without disturbing original scene"))
        {
            return false;
        }
    }

    // 帧连接先于对应场景释放；第二个场景在第一个关闭后继续渲染。
    std::unique_ptr<MapFrames> firstFrames(new MapFrames);
    if(!expect(firstFrames->Init(first,shared) && firstFrames->Settle(),
        "initialize real 2D plugin scene"))
    {
        return false;
    }
    {
        IMap* map = first->GetMap();
        MapObserver observer(map);
        const auto before = ReadMapState(map);
        if(!expect(ValidMap(map,MAP_2D,false),"initial plugin map must be valid"))
        {
            return false;
        }
        map->ChangeMapType(MAP_3D);
        if(!expect(firstFrames->Settle(),"render rejected 3D switch"))
        {
            return false;
        }
        const auto after = ReadMapState(map);
        expect(after.type == before.type && after.node == before.node &&
            after.srs == before.srs && after.terrain == before.terrain &&
            ValidMap(map,MAP_2D,false) && observer.types.empty(),
            "missing sensor must preserve complete map snapshot without notification");
        if(!expect(QFile::rename(pending,installed),
            "activate only private pending SceneShape hard link"))
        {
            return false;
        }
        const auto layersBeforeRetry = map->GetMapLayers();
        expect(first->GetPlot()->CreateSceneNode("ISatellite") == nullptr,
            "satellite creation must still fail while MapShape dependency is missing");
        expect(map->GetMapLayers() == layersBeforeRetry,
            "failed satellite creation without MapShape must leave no residual layer");
        if(!expect(QFile::rename(mapShapePending,mapShapeInstalled),
            "activate only private pending MapShape hard link"))
        {
            return false;
        }
        auto satellite = dynamic_cast<ISatellite*>(
            first->GetPlot()->CreateSceneNode("ISatellite"));
        if(!expect(satellite && map->AddSceneNode(satellite),
            "repaired dependencies must create and attach real satellite before map switch"))
        {
            return false;
        }
        map->ChangeMapType(MAP_3D);
        if(!expect(firstFrames->Settle(),"retry 3D switch after plugin repair"))
        {
            return false;
        }
        if(!expect(ValidMap(map,MAP_3D,true) &&
            observer.types == std::vector<MapType>{MAP_3D} && observer.consistent,
            "repaired plugin must publish 3D and notify exactly once"))
        {
            return false;
        }
    }

    ISceneGraph* second = manager.CreateSceneGraph(ISceneGraph::SCENEGRAPH_USER);
    if(!expect(second && !second->GetMap() && second->GetTool(),
        "same manager must create independent mapless scene after repair"))
    {
        return false;
    }
    MapFrames secondFrames;
    IWindow* firstMain = first->GetMainWindow();
    IWindow* secondMain = second->GetMainWindow();
    IWindow* firstChild = first->CreateNewWindow();
    IWindow* secondChild = second->CreateNewWindow();
    if(!expect(firstMain && secondMain && firstChild && secondChild,
        "both scenes must provide main and child windows") ||
        !expect(secondFrames.Init(second,shared) && secondFrames.Settle(),
        "initialize real mapless main window"))
    {
        return false;
    }
    {
        auto plot = first->GetPlot();
        auto map = first->GetMap();
        auto visual = dynamic_cast<ISceneVisualGroup*>(plot->CreateSceneGroup(VISUAL_GROUP));
        auto location = dynamic_cast<IMapLocation*>(plot->CreateSceneNode("IMapLocation"));
        auto point = dynamic_cast<IPoint*>(plot->CreateSceneNode("IPoint"));
        IMapLayer* layer = map->CreateLayer("NodeFrame visual location");
        if(!expect(visual && location && point && layer,
            "create real visual group and non-common map location with drawable geometry"))
        {
            return false;
        }
        ScenePos position;
        position.dX = 122.85;
        position.dY = 26.84;
        position.dZ = 1000;
        location->SetGeoPos(position);
        point->AddPoint(0,ScenePos());
        point->SetPointSize(5);
        location->SetSceneNode(point);
        SceneViewPoint view;
        view.stPos = position;
        view.stPos.dY -= .005;
        view.fAzimuth = 0;
        view.fElev = -30;
        view.fDistance = 10000;
        visual->SetViewPoint(view);
        visual->SetCanPick(true);
        if(!expect(visual->AddSceneNode(location) && first->GetRoot()->AddSceneNode(visual),
            "attach real location to visual camera and visual group to scene root"))
        {
            return false;
        }
        const auto layerID = layer->AddSceneNode(location);
        if(!expect(layerID != 0 && firstFrames->Settle(),
            "render the same real location through map layer and visual camera"))
        {
            return false;
        }
        auto node = location->AsOsgSceneNode()->GetRealNode();
        auto camera = dynamic_cast<osg::Camera*>(visual->AsOsgSceneNode()->GetOsgNode());
        auto state = node->getStateSet();
        osg::Matrixf projection;
        int textureUnit = -1;
        const auto depth = state ? state->getUniform("depthTexture") : nullptr;
        const auto project = state ? state->getUniform("textureProjMatrix") : nullptr;
        const auto texture = state ? state->getTextureAttribute(1,osg::StateAttribute::TEXTURE) : nullptr;
        bool cameraTextureMatches = false;
        if(camera)
        {
            const auto attachment = camera->getBufferAttachmentMap().find(osg::Camera::DEPTH_BUFFER);
            cameraTextureMatches = attachment != camera->getBufferAttachmentMap().end() &&
                texture && texture == attachment->second._texture.get();
        }
        expect(location->AsCommonSceneNode() == nullptr && depth && depth->get(textureUnit) &&
            textureUnit == 1 && project && project->get(projection) && camera &&
            projection == osg::Matrixf(camera->getProjectionMatrix()) && cameraTextureMatches,
            "real non-common location must receive this visual camera's uniforms and texture unit 1");
        osg::Group* layerParent = nullptr;
        for(unsigned index = 0; index < node->getNumParents(); ++index)
        {
            if(node->getParent(index) != camera)
                layerParent = node->getParent(index);
        }
        const auto pickID = visual->PickID();
        expect(pickID != 0 && plot->FindNodeByID(pickID) == visual &&
            second->GetPlot()->FindNodeByID(pickID) == nullptr,
            "real visual group picking must resolve only in its owning scene");
        visual->SetCanPick(false);
        expect(plot->FindNodeByID(pickID) == nullptr,
            "disabling visual group picking must immediately invalidate its previous ID");
        if(!expect(visual->RemoveSceneNode(location) && firstFrames->Settle(),
            "remove visual binding and render cleanup while location remains in its map layer"))
        {
            return false;
        }
        state = node->getStateSet();
        expect(!state || (!state->getUniform("depthTexture") &&
            !state->getUniform("textureProjMatrix") && !state->getUniform("textureViewMatrix") &&
            !state->getUniform("visibleColor") && !state->getUniform("hiddenColor") &&
            !state->getUniform("fFar") && !state->getUniform("fNear") &&
            !state->getTextureAttribute(1,osg::StateAttribute::TEXTURE)),
            "removing real non-common location must clear all visual uniforms and texture unit 1");
        expect(layerParent && node->getNumParents() == 1 && node->getParent(0) == layerParent &&
            layer->AddSceneNode(location) == layerID && location->SceneNode() == point,
            "visual cleanup must preserve original map layer attachment and drawable child");
        expect(first->GetRoot()->RemoveSceneNode(visual),"detach tested visual group from real root");
        layer->RemoveSceneNode(location);
        location->SetSceneNode(nullptr);
        if(!expect(map->RemoveLayer(layer) && !layer && firstFrames->Settle(),
            "release visual integration layer and settle before subsequent tool tests"))
        {
            return false;
        }
    }
    expect(manager.FindSceneGraph(firstMain) == first &&
        manager.FindSceneGraph(firstChild) == first &&
        manager.FindSceneGraph(secondMain) == second &&
        manager.FindSceneGraph(secondChild) == second &&
        !manager.FindSceneGraph(static_cast<IWindow*>(nullptr)),
        "window lookup must resolve both scenes and reject null");
    IWindow* foreign = firstChild;
    expect(!second->DeleteWindow(foreign) && foreign == firstChild &&
        first->ContainWindow(firstChild),
        "cross-scene window deletion must preserve supplied pointer and owner");
    foreign = secondChild;
    expect(!first->DeleteWindow(foreign) && foreign == secondChild &&
        second->ContainWindow(secondChild),
        "reverse cross-scene deletion must preserve supplied pointer and owner");

    {
        QQuickItem stranger;
        QQuickItem original;
        std::unique_ptr<QQuickItem> replacement(new QQuickItem);
        expect(!manager.FindSceneGraph(static_cast<QQuickItem*>(nullptr)) &&
            !manager.FindSceneGraph(&stranger) && !first->IsQuickItem(nullptr) &&
            !second->IsQuickItem(nullptr),
            "QML lookup must reject null and unbound items");
        first->SetQuickItem(&original);
        expect(first->IsUnderQML() && first->IsQuickItem(&original) &&
            manager.FindSceneGraph(&original) == first,
            "bind actual QQuickItem to first scene");
        second->SetQuickItem(&original);
        expect(!second->IsUnderQML() && !second->IsQuickItem(&original) &&
            manager.FindSceneGraph(&original) == first,
            "another scene must not steal an existing QQuickItem binding");
        first->SetQuickItem(replacement.get());
        expect(!first->IsQuickItem(&original) &&
            !manager.FindSceneGraph(&original) &&
            manager.FindSceneGraph(replacement.get()) == first,
            "rebinding must invalidate the previous QQuickItem");
        second->SetQuickItem(&original);
        expect(manager.FindSceneGraph(&original) == second &&
            second->IsUnderQML(),"released QQuickItem must be reusable");
        replacement.reset();
        expect(!first->IsUnderQML() && !first->IsQuickItem(nullptr),
            "destroyed QQuickItem must automatically invalidate binding");
    }
    expect(!second->IsUnderQML() && !second->IsQuickItem(nullptr),
        "second QQuickItem destruction must clear QML state");

    auto firstViewport = firstMain->GetMainViewPoint();
    auto secondViewport = secondMain->GetMainViewPoint();
    auto firstOsg = firstViewport ? firstViewport->AsOsgViewPoint() : nullptr;
    auto secondOsg = secondViewport ? secondViewport->AsOsgViewPoint() : nullptr;
    osg::ref_ptr<osgViewer::View> firstView =
        firstOsg ? firstOsg->GetOsgView() : nullptr;
    osg::ref_ptr<osgViewer::View> secondView =
        secondOsg ? secondOsg->GetOsgView() : nullptr;
    if(!expect(firstView.valid() && secondView.valid(),
        "both main windows must expose actual OSG views"))
    {
        return false;
    }
    ITool* firstTool = first->GetTool();
    ITool* secondTool = second->GetTool();
    const auto tools = firstTool->AllTool();
    expect(std::find(tools.begin(),tools.end(),"Malformed") == tools.end() &&
        std::find(tools.begin(),tools.end(),"Conflict") == tools.end() &&
        std::find(tools.begin(),tools.end(),"BadPath") == tools.end() &&
        std::find(tools.begin(),tools.end(),"Missing") != tools.end(),
        "tool manifest must reject malformed, conflicting and unsafe rows and parse final row");
    const auto firstBaseline = firstView->getEventHandlers().size();
    const auto secondBaseline = secondView->getEventHandlers().size();
    if(!expect(QDir::setCurrent(root + "/no-tool"),
        "change directory before first concrete tool load"))
    {
        return false;
    }
    const bool selected = firstTool->SelecteTool("IPointPick");
    if(!expect(QDir::setCurrent(root),"restore complete plugin runtime") ||
        !expect(selected && firstTool->CurrentTool() == "IPointPick" &&
        firstFrames->Settle(),"tool loader must use its fixed runtime path"))
    {
        return false;
    }
    expect(firstView->getEventHandlers().size() == firstBaseline + 1,
        "selecting point pick must attach exactly one real event handler");
    for(const char* id : {"InvalidToolID","Missing","WrongExport","IViewAnalysis","IMeasure"})
    {
        if(!expect(!firstTool->SelecteTool(id) &&
            firstTool->CurrentTool() == "IPointPick",
            "invalid ID, missing DLL, wrong export or empty factory must retain tool") ||
            !expect(firstFrames->Settle(),"settle rejected tool selection"))
        {
            return false;
        }
        expect(firstView->getEventHandlers().size() == firstBaseline + 1,
            "rejected selection must retain exactly one handler");
    }
    // 强引用保留旧登记，按身份寻找新增处理器，避免地址复用和顺序假设。
    auto previousHandlers = firstView->getEventHandlers();
    if(!expect(firstTool->SelecteTool("IntersectionPick") &&
        firstTool->CurrentTool() == "IntersectionPick" && firstFrames->Settle(),
        "intersection pick must initialize on actual map scene"))
    {
        return false;
    }
    expect(firstView->getEventHandlers().size() == firstBaseline + 1,
        "switching tools must replace the existing handler");
    osg::ref_ptr<osgGA::GUIEventHandler> intersectionHandler;
    unsigned addedHandlers = 0;
    for(const auto& handler : firstView->getEventHandlers())
    {
        if(std::find(previousHandlers.begin(),previousHandlers.end(),handler) ==
            previousHandlers.end())
        {
            intersectionHandler = dynamic_cast<osgGA::GUIEventHandler*>(handler.get());
            ++addedHandlers;
        }
    }
    if(!expect(addedHandlers == 1 && intersectionHandler.valid(),
        "intersection selection must expose exactly one new real GUI event handler"))
    {
        return false;
    }
    if(!expect(secondTool->SelecteTool("IPointPick") &&
        secondTool->CurrentTool() == "IPointPick" && secondFrames.Settle(),
        "point pick must initialize without a map") ||
        !expect(!secondTool->SelecteTool("IntersectionPick") &&
        secondTool->CurrentTool() == "IPointPick" && secondFrames.Settle(),
        "failed mapless InitTool must preserve previous tool"))
    {
        return false;
    }
    expect(secondView->getEventHandlers().size() == secondBaseline + 1,
        "failed mapless initialization must preserve exactly one handler");

    {
        struct Picks final:public PickMessage
        {
            void PickID(unsigned int,unsigned int type) override
            {
                ++calls;
                leftPush = leftPush && type == 1;
            }
            unsigned calls{0};
            bool leftPush{true};
        } picks;
        osg::ref_ptr<osgGA::GUIEventAdapter> event = new osgGA::GUIEventAdapter;
        event->setEventType(osgGA::GUIEventAdapter::PUSH);
        event->setButton(osgGA::GUIEventAdapter::LEFT_MOUSE_BUTTON);
        event->setButtonMask(osgGA::GUIEventAdapter::LEFT_MOUSE_BUTTON);
        event->setX(0.0f);
        event->setY(0.0f);
        // 订阅期间不提前返回，所有断言后明确解除栈对象登记。
        firstTool->SubPickMessage(&picks);
        firstTool->SubPickMessage(&picks);
        intersectionHandler->handle(*event,*firstView);
        expect(picks.calls == 0,"real pick callback must remain queued before delivery");
        QCoreApplication::sendPostedEvents(nullptr,QEvent::MetaCall);
        expect(picks.calls == 1 && picks.leftPush,
            "duplicate subscription must receive exactly one active left-push callback");

        intersectionHandler->handle(*event,*firstView);
        firstTool->UnSubPickMessage(&picks);
        firstTool->SubPickMessage(&picks);
        QCoreApplication::sendPostedEvents(nullptr,QEvent::MetaCall);
        expect(picks.calls == 1,
            "queued pick must not reach a new subscription at the same address");
        intersectionHandler->handle(*event,*firstView);
        QCoreApplication::sendPostedEvents(nullptr,QEvent::MetaCall);
        expect(picks.calls == 2,
            "fresh pick must reach the replacement subscription exactly once");

        intersectionHandler->handle(*event,*firstView);
        firstTool->UnSelecteTool();
        firstTool->UnSelecteTool();
        QCoreApplication::sendPostedEvents(nullptr,QEvent::MetaCall);
        expect(picks.calls == 2,
            "canceling tool must discard its already queued pick callback");
        // 保留真实旧处理器，在工具释放后再次触发也必须安全失效。
        intersectionHandler->handle(*event,*firstView);
        QCoreApplication::sendPostedEvents(nullptr,QEvent::MetaCall);
        expect(picks.calls == 2,
            "retained canceled handler must not deliver another pick message");
        firstTool->UnSubPickMessage(&picks);
    }
    previousHandlers.clear();
    intersectionHandler = nullptr;
    if(!expect(firstFrames->Settle(),"settle repeated tool cancellation"))
    {
        return false;
    }
    expect(firstTool->CurrentTool().empty() &&
        firstView->getEventHandlers().size() == firstBaseline,
        "canceling twice must restore baseline handlers");
    if(!expect(firstTool->SelecteTool("IPointPick"),
        "select tool for same-frame cancellation"))
    {
        return false;
    }
    firstTool->UnSelecteTool();
    if(!expect(firstFrames->Settle(),"settle same-frame select and cancel"))
    {
        return false;
    }
    expect(firstTool->CurrentTool().empty() &&
        firstView->getEventHandlers().size() == firstBaseline,
        "same-frame selection and cancellation must leave no handler");
    if(!expect(firstTool->SelecteTool("IPointPick") && firstFrames->Settle(),
        "activate tool before independent scene deletion"))
    {
        return false;
    }

    firstFrames.reset();
    firstView = nullptr;
    if(!expect(manager.DeleteSceneGraph(first) && !first,
        "delete one scene with an active tool"))
    {
        return false;
    }
    expect(manager.FindSceneGraph(secondMain) == second &&
        manager.FindSceneGraph(secondChild) == second &&
        second->ContainWindow(secondMain) && second->ContainWindow(secondChild) &&
        second->GetTool() == secondTool &&
        secondTool->CurrentTool() == "IPointPick",
        "scene deletion must preserve surviving windows and current tool");
    if(!expect(secondFrames.Settle(),
        "surviving scene must execute real viewer frames after peer deletion"))
    {
        return false;
    }
    expect(secondView->getEventHandlers().size() == secondBaseline + 1,
        "peer deletion must preserve surviving active handler");
    secondTool->UnSelecteTool();
    secondTool->UnSelecteTool();
    if(!expect(secondFrames.Settle(),"cancel surviving scene tool"))
    {
        return false;
    }
    expect(secondTool->CurrentTool().empty() &&
        secondView->getEventHandlers().size() == secondBaseline,
        "surviving scene cancellation must restore its own handler baseline");
    if(passed)
    {
        std::cout << "NodeFrame Plugins: PASS" << std::endl;
    }
    return passed;
}

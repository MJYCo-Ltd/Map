#ifndef NODEFRAME_FLASH_PIXELS_HPP
#define NODEFRAME_FLASH_PIXELS_HPP

#include <QOpenGLFramebufferObject>
#include <QOpenGLFunctions>
#include <osg/FrameStamp>
#include <osg/Geode>
#include <osg/State>
#include <osgViewer/Viewer>
#include <osgViewer/GraphicsWindow>

// 在 main.cpp 定义真实 Scene/Resources 后包含；调用时已有当前离屏 Qt 上下文。
void TestFlashPixels()
{
    Scene scene;
    ImplSceneFlashGroup<ISceneFlashGroup> first(&scene),other(&scene);
    ImplSceneGroup<ISceneGroup> plainChild(&scene),ownFlashChild(&scene),otherChild(&scene);
    first.Init(); other.Init();
    plainChild.Init(); ownFlashChild.Init(); otherChild.Init();
    auto quad=[](float left,float right) {
        osg::ref_ptr<osg::Geometry> geometry=new osg::Geometry;
        osg::ref_ptr<osg::Vec3Array> vertices=new osg::Vec3Array;
        vertices->push_back(osg::Vec3(left,-.8f,0));
        vertices->push_back(osg::Vec3(right,-.8f,0));
        vertices->push_back(osg::Vec3(left,.8f,0));
        vertices->push_back(osg::Vec3(right,.8f,0));
        geometry->setVertexArray(vertices);
        osg::ref_ptr<osg::Vec4Array> colors=new osg::Vec4Array;
        colors->push_back(osg::Vec4(1,1,1,1));
        geometry->setColorArray(colors,osg::Array::BIND_OVERALL);
        geometry->addPrimitiveSet(new osg::DrawArrays(GL_TRIANGLE_STRIP,0,4));
        geometry->setUseDisplayList(false);
        geometry->setUseVertexBufferObjects(true);
        osg::ref_ptr<osg::Geode> geode=new osg::Geode;
        geode->addDrawable(geometry);
        return geode;
    };
    static_cast<osg::Group*>(plainChild.GetOsgNode())->addChild(quad(-.95f,-.38f));
    static_cast<osg::Group*>(ownFlashChild.GetOsgNode())->addChild(quad(-.28f,.28f));
    static_cast<osg::Group*>(otherChild.GetOsgNode())->addChild(quad(.38f,.95f));
    first.AddSceneNode(&plainChild);
    first.AddSceneNode(&ownFlashChild);
    other.AddSceneNode(&otherChild);
    first.SetFlashColor(SceneColor(1,0,0,1));
    other.SetFlashColor(SceneColor(0,0,1,1));
    auto ability=static_cast<ICommonSceneNode&>(ownFlashChild).
        GetOrCreateAbility(FLASH_ABILITY)->AsFlashAbility();
    ability->SetFlashColor(SceneColor(0,1,0,1));
    ability->SetFlashFreq(1);
    scene.renderer.UpdateRender();

    QOpenGLFramebufferObjectFormat format;
    format.setAttachment(QOpenGLFramebufferObject::CombinedDepthStencil);
    QOpenGLFramebufferObject target(96,96,format);
    if(!Check(target.isValid() && target.bind(),"flash pixels require a real Qt FBO")) return;
    osg::ref_ptr<osg::Group> root=new osg::Group;
    root->addChild(first.GetRealNode());
    root->addChild(other.GetRealNode());
    osgEarth::VirtualProgram::getOrCreate(root->getOrCreateStateSet());
    osg::ref_ptr<osg::Uniform> frameTime=new osg::Uniform("osg_FrameTime",.75f);
    root->getOrCreateStateSet()->addUniform(frameTime);
    osg::ref_ptr<osgViewer::GraphicsWindowEmbedded> window=
        new osgViewer::GraphicsWindowEmbedded(0,0,96,96);
    window->setDefaultFboId(target.handle());
    window->getState()->setUseModelViewAndProjectionUniforms(true);
    window->getState()->setUseVertexAttributeAliasing(true);
    osgViewer::Viewer viewer;
    viewer.setThreadingModel(osgViewer::Viewer::SingleThreaded);
    viewer.setReleaseContextAtEndOfFrameHint(false);
    auto camera=viewer.getCamera();
    camera->setGraphicsContext(window);
    camera->setViewport(0,0,96,96);
    camera->setDrawBuffer(GL_COLOR_ATTACHMENT0);
    camera->setReadBuffer(GL_COLOR_ATTACHMENT0);
    camera->setClearColor(osg::Vec4(0,0,0,1));
    camera->setProjectionMatrixAsOrtho(-1,1,-1,1,-1,1);
    camera->setViewMatrix(osg::Matrix::identity());
    camera->setComputeNearFarMode(osg::CullSettings::DO_NOT_COMPUTE_NEAR_FAR);
    viewer.setSceneData(root);
    viewer.realize();
    auto render=[&](float phase,const char* label,int red,int green,int blue) {
        // 仅控制相位，颜色、频率和 shader 来自真实模板与 Data/GLSL/Flash.glsl。
        for(auto node : {first.GetRealNode(),other.GetRealNode(),ownFlashChild.GetRealNode()})
        {
            auto state=node->getStateSet();
            if(state && state->getUniform("flashStartTime"))
                state->getUniform("flashStartTime")->set(0.f);
        }
        frameTime->set(phase);
        viewer.advance(phase);
        viewer.getFrameStamp()->setReferenceTime(phase);
        viewer.eventTraversal();
        viewer.updateTraversal();
        viewer.renderingTraversals();
        unsigned char pixels[3][4]{};
        auto gl=QOpenGLContext::currentContext()->functions();
        for(int column=0;column<3;++column)
            gl->glReadPixels(16+32*column,48,1,1,GL_RGBA,GL_UNSIGNED_BYTE,pixels[column]);
        const int expected[3]={red,green,blue};
        bool passed=true;
        for(int column=0;column<3;++column)
            for(int channel=0;channel<3;++channel)
                passed &= std::abs(int(pixels[column][channel])-
                    ((expected[column] & (1 << channel)) ? 255 : 0)) <= 3;
        if(!passed)
        {
            std::cerr << "flash pixel RGB: ";
            for(const auto& pixel : pixels)
                std::cerr << int(pixel[0]) << ',' << int(pixel[1]) << ',' << int(pixel[2]) << ' ';
            std::cerr << std::endl;
        }
        Check(passed,label);
        Check(gl->glGetError() == GL_NO_ERROR,"flash pixel render must not produce GL errors");
    };
    // bit0/1/2 对应 R/G/B；三个采样点分别为组子节点、自身能力子节点、另一组。
    render(.75f,"enabled groups must tint pixels and respect child ability",1,2,4);
    render(.25f,"flash clear half-period must retain original white pixels",7,7,7);
    first.SetFlash(false);
    scene.renderer.UpdateRender();
    render(.75f,"disabled group must clear tint while child ability and other group remain",7,2,4);
    first.SetFlash(true);
    scene.renderer.UpdateRender();
    render(.75f,"reopened group must restore tint without changing other instances",1,2,4);
    first.SetFlashColor(SceneColor(1,1,0,1));
    first.SetFlashFreq(2);
    scene.renderer.UpdateRender();
    render(.375f,"color and frequency updates must affect only the selected group",3,7,7);
    viewer.setDone(true);
    viewer.setSceneData(nullptr);
    root->releaseGLObjects(window->getState());
    window->getState()->releaseGLObjects();
    target.release();
}

#endif

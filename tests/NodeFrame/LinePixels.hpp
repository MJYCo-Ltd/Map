#ifndef NODEFRAME_LINE_PIXELS_HPP
#define NODEFRAME_LINE_PIXELS_HPP

#include "PixelView.hpp"
#include "Plot/SceneShape/DrawShape/SceneLine.h"
#include <QOpenGLContext>
#include <QOpenGLFunctions>
#include <cmath>

// Scene/Check 来自 main.cpp；生产 CSceneLine、资源状态及 GLSL 均不替换。
void TestLinePixels()
{
    Scene scene;
    CSceneLine line(&scene);
    line.Init();
    line.SetColor(SceneColor(1,1,1,1));
    line.SetMultPos({ScenePos{-.8,0,0},ScenePos{.8,0,0}});
    scene.renderer.UpdateRender();
    const auto geometry=dynamic_cast<osg::Geometry*>(line.GetOsgNode());
    const auto previous=geometry ? dynamic_cast<osg::Vec3Array*>(
        geometry->getVertexAttribArray(osg::Drawable::ATTRIBUTE_6)) : nullptr;
    const auto next=geometry ? dynamic_cast<osg::Vec3Array*>(
        geometry->getVertexAttribArray(osg::Drawable::ATTRIBUTE_7)) : nullptr;
    Check(line.GetLineWidth() == 1 && previous && next && previous->size() == 2 &&
          next->size() == 2 && previous->at(1) == osg::Vec3(-.8f,0,0) &&
          next->at(0) == osg::Vec3(.8f,0,0),
          "1px production line must populate both actual adjacent-point vertex arrays");
    PixelView first(256,192),second(192,144);
    if(!Check(first.valid() && second.valid(),"line pixels require real Qt FBOs")) return;
    first.root->addChild(line.GetRealNode());
    second.root->addChild(line.GetRealNode());
    auto gl=QOpenGLContext::currentContext()->functions();
    auto widthAt=[&](PixelView& view,const osg::Vec3d& a,const osg::Vec3d& b,
                     float expected,const char* label) {
        view.render();
        const auto viewport=view.camera()->getViewport();
        const int width=static_cast<int>(viewport->width());
        const int height=static_cast<int>(viewport->height());
        std::vector<unsigned char> pixels(static_cast<size_t>(width)*height*4);
        gl->glReadPixels(static_cast<int>(viewport->x()),static_cast<int>(viewport->y()),
                         width,height,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
        const osg::Matrix matrix=view.camera()->getViewMatrix()*
            view.camera()->getProjectionMatrix()*viewport->computeWindowMatrix();
        const osg::Vec3d start=a*matrix,end=b*matrix;
        osg::Vec2d tangent(end.x()-start.x(),end.y()-start.y());
        if(!Check(tangent.length() >= 24,"line width sample must span the full 24px measurement band")) return;
        tangent.normalize();
        const osg::Vec2d normal(-tangent.y(),tangent.x());
        const osg::Vec2d center((start.x()+end.x())*.5,(start.y()+end.y())*.5);
        unsigned lit=0;
        for(int y=0;y<height;++y)
            for(int x=0;x<width;++x)
            {
                const osg::Vec2d delta(x+viewport->x()+.5-center.x(),
                                       y+viewport->y()+.5-center.y());
                if(std::abs(delta*tangent) < 12 && std::abs(delta*normal) < 16 &&
                    pixels[(static_cast<size_t>(y)*width+x)*4] > 127) ++lit;
            }
        const double measured=lit/24.0;
        const bool passed=std::abs(measured-expected) <= .75;
        if(!passed) std::cerr << label << ": expected " << expected << "px, measured "
                             << measured << "px" << std::endl;
        Check(passed,label);
        Check(gl->glGetError() == GL_NO_ERROR,"line pixel render must not produce GL errors");
    };
    for(unsigned width : {1u,3u,8u})
    {
        line.SetLineWidth(width);
        scene.renderer.UpdateRender();
        for(double distance : {2.5,5.0})
            for(double angle : {0.0,.65,1.57})
            {
                first.camera()->setProjectionMatrixAsPerspective(45,256.0/192.0,.1,100);
                first.camera()->setViewMatrixAsLookAt(osg::Vec3d(.6,.4,distance),osg::Vec3d(),
                    osg::Vec3d(std::sin(angle),std::cos(angle),0));
                widthAt(first,osg::Vec3d(-.8,0,0),osg::Vec3d(.8,0,0),width,
                    "line width must survive camera zoom and rotation");
            }
    }
    line.SetLineWidth(8);
    line.SetMultPos({ScenePos{-.8,-.35,0},ScenePos{0,0,0},ScenePos{0,0,0},ScenePos{.25,.75,0}});
    scene.renderer.UpdateRender();
    first.camera()->setViewMatrix(osg::Matrix::identity());
    first.camera()->setProjectionMatrixAsOrtho(-1,1,-1,1,-1,1);
    second.camera()->setViewport(17,23,137,93);
    second.camera()->setProjectionMatrixAsOrtho(-1,1,-1,1,-1,1);
    for(auto view : {&first,&second,&first})
    {
        widthAt(*view,osg::Vec3d(-.8,-.35,0),osg::Vec3d(0,0,0),8,
            "shared line must retain pixel width before a repeated corner in each viewport");
        widthAt(*view,osg::Vec3d(0,0,0),osg::Vec3d(.25,.75,0),8,
            "shared line must retain pixel width after a repeated corner in each viewport");
    }
    line.SetLineType(ILine::DOTTED_LINE);
    for(bool vertical : {false,true})
    {
        line.SetMultPos(vertical ? std::vector<ScenePos>{ScenePos{0,-.8,0},ScenePos{0,.8,0}} :
                                  std::vector<ScenePos>{ScenePos{-.8,0,0},ScenePos{.8,0,0}});
        scene.renderer.UpdateRender();
        for(int pass=0;pass<3;++pass)
        {
            second.render();
            first.render();
            unsigned char dotted[192*4]{};
            // 横向 x=32..223、纵向 y=24..167 均在各自线段内部，采样穿过线中心。
            gl->glReadPixels(vertical ? 128 : 32,vertical ? 24 : 96,
                             vertical ? 1 : 192,vertical ? 144 : 1,
                             GL_RGBA,GL_UNSIGNED_BYTE,dotted);
            const unsigned samples=vertical ? 144 : 192;
            const unsigned lower=vertical ? 38 : 50,upper=vertical ? 106 : 140;
            unsigned lit=0;
            for(unsigned sample=0;sample<samples;++sample) lit += dotted[sample*4] > 127;
            if(lit <= lower || lit >= upper)
                std::cerr << (vertical ? "vertical" : "horizontal") << " dotted line pass "
                    << pass << " pixel count: " << lit << '/' << samples << " lit" << std::endl;
            Check(lit > lower && lit < upper,vertical ?
                "vertical dotted line must retain visible and discarded pattern pixels" :
                "dotted line must retain visible and discarded pattern pixels");
            Check(gl->glGetError() == GL_NO_ERROR,"switched-view dotted render must not produce GL errors");
        }
    }
    line.SetMultPos({ScenePos{-.8,0,0},ScenePos{.8,0,0}});
    line.SetLineType(ILine::SOLID_LINE);
    line.OpenGlow(true);
    scene.renderer.UpdateRender();
    first.camera()->setClearColor(osg::Vec4(0,0,0,0));
    first.render();
    unsigned char center[4]{},edge[4]{};
    gl->glReadPixels(128,96,1,1,GL_RGBA,GL_UNSIGNED_BYTE,center);
    gl->glReadPixels(128,99,1,1,GL_RGBA,GL_UNSIGNED_BYTE,edge);
    Check(center[3] > 100 && edge[3] < 30,
        "glowing line must retain its opaque center and fading edge");
    line.OpenGlow(false);
    scene.renderer.UpdateRender();
    first.camera()->setClearColor(osg::Vec4(0,0,0,1));
    // 一个端点在眼后，近面裁剪后仍须得到有限、连续的可见线段。
    // 近面交点 x≈508px，前端点 x≈47px；参考点 x≈161/56px，
    // 采样中心约109px，完整24px测量带位于可见线段内部。
    line.SetMultPos({ScenePos{.3,0,.2},ScenePos{-.7,0,-2}});
    scene.renderer.UpdateRender();
    first.camera()->setProjectionMatrixAsPerspective(45,256.0/192.0,.1,100);
    widthAt(first,osg::Vec3d(.05,0,-.35),osg::Vec3d(-.45,0,-1.45),8,
        "line crossing the eye must clip before projection and retain pixel width");
    line.OpenGlow(true);
    scene.renderer.UpdateRender();
    first.camera()->setClearColor(osg::Vec4(0,0,0,0));
    first.render();
    gl->glReadPixels(109,96,1,1,GL_RGBA,GL_UNSIGNED_BYTE,center);
    gl->glReadPixels(109,99,1,1,GL_RGBA,GL_UNSIGNED_BYTE,edge);
    Check(center[3] > 100 && edge[3] < 30,
        "near-clipped glowing line must retain its screen-space fading profile");
    line.OpenGlow(false);
    scene.renderer.UpdateRender();
    first.camera()->setClearColor(osg::Vec4(0,0,0,1));
    line.SetMultPos({ScenePos{0,0,-1},ScenePos{0,0,-2}});
    scene.renderer.UpdateRender();
    first.render();
    std::vector<unsigned char> pixels(256*192*4);
    gl->glReadPixels(0,0,256,192,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
    bool empty=true;
    for(size_t pixel=0;pixel<pixels.size();pixel+=4) empty &= pixels[pixel] == 0;
    Check(empty,"zero projected length must not emit a spike or NaN geometry");
    Check(gl->glGetError() == GL_NO_ERROR,"degenerate line render must not produce GL errors");
    // 每个兼容场景独享节点、资源状态与视图，不在已有绘制状态里覆盖后删除相机 uniform。
    for(bool legacy : {false,true})
    {
        Scene compatibilityScene;
        CSceneLine compatibilityLine(&compatibilityScene);
        compatibilityLine.Init();
        compatibilityLine.SetColor(SceneColor(1,1,1,1));
        compatibilityLine.SetLineWidth(8);
        compatibilityLine.SetMultPos({ScenePos{-.8,0,0},ScenePos{.8,0,0}});
        compatibilityScene.renderer.UpdateRender();
        PixelView compatibilityView(256,192);
        if(!Check(compatibilityView.valid(),"line compatibility pixels require a real Qt FBO")) return;
        compatibilityView.root->addChild(compatibilityLine.GetRealNode());
        auto state=compatibilityLine.GetOsgNode()->getOrCreateStateSet();
        state->addUniform(new osg::Uniform("cameraSize",
            legacy ? osg::Vec2(256,192) : osg::Vec2(13,17)));
        if(legacy) state->addUniform(new osg::Uniform("oe_Camera",osg::Vec3(0,0,1)));
        widthAt(compatibilityView,osg::Vec3d(-.8,0,0),osg::Vec3d(.8,0,0),8,
            legacy ? "legacy cameraSize must retain line rendering without a valid oe_Camera" :
                     "current camera viewport must take precedence over a stale legacy cameraSize");
    }
}

#endif

#ifndef NODEFRAME_VISUAL_PIXELS_HPP
#define NODEFRAME_VISUAL_PIXELS_HPP

#include "PixelView.hpp"
#include <Inner/Common/ImplSceneVisualGroup.hpp>
#include <Plot/Common/ISceneVisualGroup.h>
#include <QOpenGLFunctions>
#include <osg/MatrixTransform>

// Real template, resource shader, pre-render depth camera and GPU pixels.
void TestVisualPixels()
{
    const osg::Vec4 material(.7f,.2f,.1f,.6f);
    auto rectangle=[&](const osg::Vec3& a,const osg::Vec3& b,
                       const osg::Vec3& c,const osg::Vec3& d) {
        osg::ref_ptr<osg::Geometry> geometry=new osg::Geometry;
        osg::ref_ptr<osg::Vec3Array> vertices=new osg::Vec3Array;
        for(const auto& point : {a,b,c,d}) vertices->push_back(point);
        geometry->setVertexArray(vertices);
        osg::ref_ptr<osg::Vec4Array> colors=new osg::Vec4Array;
        colors->push_back(material);
        geometry->setColorArray(colors,osg::Array::BIND_OVERALL);
        geometry->addPrimitiveSet(new osg::DrawArrays(GL_TRIANGLE_STRIP,0,4));
        geometry->setUseDisplayList(false);
        geometry->setUseVertexBufferObjects(true);
        osg::ref_ptr<osg::Geode> geode=new osg::Geode;
        geode->addDrawable(geometry);
        return geode;
    };
    for(int coordinates=0;coordinates<3;++coordinates)
    {
        Scene scene;
        ImplSceneVisualGroup<ISceneVisualGroup> visual(&scene),other(&scene);
        ImplSceneGroup<ISceneGroup> surface(&scene),occluder(&scene);
        visual.Init(); other.Init(); surface.Init(); occluder.Init();
        struct ExistingCull:osg::NodeCallback
        {
            unsigned calls{};
            void operator()(osg::Node* node,osg::NodeVisitor* visitor) override
            {
                ++calls;
                traverse(node,visitor);
            }
        };
        osg::ref_ptr<ExistingCull> existingCull=new ExistingCull;
        surface.GetRealNode()->addCullCallback(existingCull);
        // Arbitrary application userdata must never be mistaken for our binding.
        surface.GetRealNode()->getOrCreateStateSet()->setUserData(existingCull);
        const double scale=coordinates == 1 ? .1 : 1.;
        osg::Matrixd localToWorld;
        SceneViewPoint viewpoint;
        viewpoint.fElev=-18.4349488f;
        viewpoint.fDistance=float(25*scale);
        if(coordinates == 2)
        {
            viewpoint.stPos={37,25,2};
            const auto basis=GisMath::LOCAL2GLOBAL(37*DD2R,25*DD2R);
            double x,y,z;
            GisMath::LBH2XYZ(37*DD2R,25*DD2R,0,x,y,z);
            for(int column=0;column<3;++column)
            {
                Math::CVector axis;
                axis.Set(column == 0 ? 1 : 0,column == 1 ? 1 : 0,column == 2 ? 1 : 0);
                const auto global=basis*axis;
                localToWorld(column,0)=global.GetX();
                localToWorld(column,1)=global.GetY();
                localToWorld(column,2)=global.GetZ();
            }
            localToWorld.setTrans(x,y,z);
        }
        else
        {
            visual.SetPosIsGeo(false);
            other.SetPosIsGeo(false);
            if(coordinates == 1)
                localToWorld.setTrans(6378137.123,1458321.456,4765123.789);
            const osg::Vec3d eye=osg::Vec3d(0,0,2*scale)*localToWorld;
            viewpoint.stPos={eye.x(),eye.y(),eye.z()};
        }
        visual.SetViewPoint(viewpoint);
        visual.SetFovy(60);
        visual.SetAspect(1);
        SceneViewPoint otherViewpoint=viewpoint;
        otherViewpoint.fDistance=float(6*scale);
        other.SetViewPoint(otherViewpoint);
        other.SetFovy(80);
        other.SetAspect(1);
        osg::ref_ptr<osg::MatrixTransform> placement=new osg::MatrixTransform(localToWorld);
        placement->addChild(rectangle(osg::Vec3(-8,2,0)*scale,osg::Vec3(8,2,0)*scale,
                                     osg::Vec3(-8,14,0)*scale,osg::Vec3(8,14,0)*scale));
        osg::ref_ptr<osg::MatrixTransform> obstaclePlacement=new osg::MatrixTransform(localToWorld);
        obstaclePlacement->addChild(rectangle(osg::Vec3(-.8f,5,0)*scale,osg::Vec3(.8f,5,0)*scale,
                                     osg::Vec3(-.8f,5,2.4f)*scale,osg::Vec3(.8f,5,2.4f)*scale));
        static_cast<osg::Group*>(surface.GetOsgNode())->addChild(placement);
        static_cast<osg::Group*>(occluder.GetOsgNode())->addChild(obstaclePlacement);
        visual.AddSceneNode(&surface);
        visual.AddSceneNode(&occluder);
        // Shared occluder displays the later group, whose far plane is much
        // nearer. The earlier group's ground must still see the correct shadow.
        other.AddSceneNode(&occluder);
        scene.renderer.UpdateRender();

        PixelView view(256,256);
        PixelView secondary(256,256);
        if(!Check(view.valid() && secondary.valid(),"visual pixels require real Qt FBOs")) return;
        view.root->addChild(visual.GetRealNode());
        view.root->addChild(other.GetRealNode());
        view.root->addChild(surface.GetRealNode());
        view.root->addChild(occluder.GetRealNode());
        secondary.root->addChild(visual.GetRealNode());
        secondary.root->addChild(other.GetRealNode());
        secondary.root->addChild(surface.GetRealNode());
        secondary.root->addChild(occluder.GetRealNode());
        const osg::Vec3d target=osg::Vec3d(0,8,0)*scale*localToWorld;
        const osg::Vec3d up=osg::Matrixd::transform3x3(osg::Vec3d(0,0,1),localToWorld);
        const osg::Vec3d eyes[]={osg::Vec3d(10,10,12),osg::Vec3d(-9,12,9),osg::Vec3d(4,18,14)};
        for(int angle=0;angle<3;++angle)
        {
          for(auto current : {&view,&secondary})
          {
            const int cameraAngle=current == &view ? angle : (angle+1)%3;
            current->camera()->setProjectionMatrixAsPerspective(cameraAngle == 1 ? 38 : 55,1,.01*scale,100*scale);
            current->camera()->setViewMatrixAsLookAt(eyes[cameraAngle]*scale*localToWorld,target,up);
            current->render();
            auto gl=QOpenGLContext::currentContext()->functions();
            const osg::Matrixd toPixel=current->camera()->getViewMatrix()*
                current->camera()->getProjectionMatrix()*current->camera()->getViewport()->computeWindowMatrix();
            // Occluder at y=5 casts a known shadow onto y=8: |x| < 1.28.
            const double samples[]={-1.65,-1.05,0,1.05,1.65,6};
            for(int sample=0;sample<6;++sample)
            {
                const auto pixel=(osg::Vec3d(samples[sample],8,0)*scale*localToWorld)*toPixel;
                unsigned char rgba[4]{};
                gl->glReadPixels(int(pixel.x()),int(pixel.y()),1,1,GL_RGBA,GL_UNSIGNED_BYTE,rgba);
                const bool outside=sample == 5;
                const bool visible=sample == 0 || sample == 4;
                const int expected[]={outside ? 179 : visible ? 0 : 179,
                                      outside ? 51 : visible ? 179 : 0,
                                      outside ? 26 : 0,153};
                bool passed=true;
                for(int channel=0;channel<4;++channel)
                    passed &= std::abs(int(rgba[channel])-expected[channel]) <= 4;
                if(!passed)
                    std::cerr << "visual coordinates=" << coordinates << " camera=" << cameraAngle
                              << " secondary=" << (current == &secondary)
                              << " sample=" << sample << " RGBA=" << int(rgba[0]) << ','
                              << int(rgba[1]) << ',' << int(rgba[2]) << ',' << int(rgba[3]) << std::endl;
                Check(passed,"visual GPU pixels must keep shadow, frustum, material brightness and alpha across camera moves");
            }
            Check(gl->glGetError() == GL_NO_ERROR,"visual pixel rendering must not produce GL errors");
          }
        }
        Check(existingCull->calls >= 12,"visual binding must preserve existing cull callbacks in both viewports");
        visual.RemoveSceneNode(&surface);
        scene.renderer.UpdateRender();
        Check(surface.GetRealNode()->getCullCallback() == existingCull.get() &&
              existingCull->getNestedCallback() == nullptr,
              "visual unbinding must remove only its callback and leave the original callback intact");
        view.render();
    }
}

#endif

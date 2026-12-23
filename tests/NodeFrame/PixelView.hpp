#ifndef NODEFRAME_PIXEL_VIEW_HPP
#define NODEFRAME_PIXEL_VIEW_HPP

#include <QOpenGLFramebufferObject>
#include <osg/Group>
#include <osg/State>
#include <osg/FrameStamp>
#include <osgEarth/VirtualProgram>
#include <osgEarth/CullingUtils>
#include <osgViewer/Viewer>
#include <osgViewer/GraphicsWindow>
#include <SceneCore/Window/QtFBOWindow.h>

// 调用方持有当前 Qt OpenGL 上下文；本类只拥有离屏目标和 OSG 视图。
class PixelView
{
public:
    PixelView(int width,int height):root(new osg::Group),target(width,height,format())
    {
        if(!target.isValid() || !target.bind()) return;
        window=new osgViewer::GraphicsWindowEmbedded(0,0,width,height);
        QtFBOWindow::ConfigurePointSpriteState(window->getState(),
            QOpenGLContext::currentContext());
        window->setDefaultFboId(target.handle());
        window->getState()->setUseModelViewAndProjectionUniforms(true);
        window->getState()->setUseVertexAttributeAliasing(true);
        viewer.setThreadingModel(osgViewer::Viewer::SingleThreaded);
        viewer.setReleaseContextAtEndOfFrameHint(false);
        auto viewCamera=viewer.getCamera();
        viewCamera->addCullCallback(new osgEarth::Util::InstallCameraUniform);
        viewCamera->setGraphicsContext(window);
        viewCamera->setViewport(0,0,width,height);
        viewCamera->setDrawBuffer(GL_COLOR_ATTACHMENT0);
        viewCamera->setReadBuffer(GL_COLOR_ATTACHMENT0);
        viewCamera->setClearColor(osg::Vec4(0,0,0,1));
        viewCamera->setProjectionMatrixAsOrtho(-1,1,-1,1,-1,1);
        viewCamera->setViewMatrix(osg::Matrix::identity());
        viewCamera->setComputeNearFarMode(osg::CullSettings::DO_NOT_COMPUTE_NEAR_FAR);
        osgEarth::VirtualProgram::getOrCreate(root->getOrCreateStateSet());
        viewer.setSceneData(root);
        viewer.realize();
    }

    ~PixelView()
    {
        if(!window) return;
        target.bind();
        viewer.setDone(true);
        viewer.setSceneData(nullptr);
        root->releaseGLObjects(window->getState());
        window->getState()->releaseGLObjects();
        target.release();
    }

    osg::Camera* camera() { return viewer.getCamera(); }
    bool valid() const { return target.isValid() && window.valid() && viewer.isRealized(); }
    void render()
    {
        target.bind();
        viewer.frame();
        target.bind();
    }

    // 闪烁回归同时控制仿真时钟和 reference time，保留原先的固定相位。
    void render(double phase)
    {
        target.bind();
        viewer.advance(phase);
        viewer.getFrameStamp()->setReferenceTime(phase);
        viewer.eventTraversal();
        viewer.updateTraversal();
        viewer.renderingTraversals();
        target.bind();
    }

    osg::ref_ptr<osg::Group> root;

private:
    static QOpenGLFramebufferObjectFormat format()
    {
        QOpenGLFramebufferObjectFormat result;
        result.setAttachment(QOpenGLFramebufferObject::CombinedDepthStencil);
        return result;
    }
    QOpenGLFramebufferObject target;
    osg::ref_ptr<osgViewer::GraphicsWindowEmbedded> window;
    osgViewer::Viewer viewer;
};

#endif

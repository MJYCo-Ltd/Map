#ifndef IMPL_SCENE_VISUAL_GROUP_H
#define IMPL_SCENE_VISUAL_GROUP_H

#include <VersionMathCommon.h>
#include <GisMath/GisMath.h>
#include <SceneGraph/ViewType.h>
#include <Inner/Common/ImplSceneGroup.hpp>
#include <Inner/ILoadResource.h>
#include <osgDB/WriteFile>

struct MyCameraPostDrawCallback : public osg::Camera::DrawCallback
{
    MyCameraPostDrawCallback(osg::Image* image):
        _image(image)
    {
    }

    virtual void operator () (const osg::Camera& camera) const
    {
        osgDB::writeImageFile(*_image,"E:/skyup.bmp");
    }
    osg::Image* _image;
};

/**
 *  实现ISceneVisualGroup的接口
 */
template <typename T>
class ImplSceneVisualGroup:public ImplSceneGroup<T>
{
public:
    CONSTRUCTOR(ImplSceneVisualGroup,ImplSceneGroup<T>)

    ~ImplSceneVisualGroup() override
    {
        // 在本类虚函数和覆盖对象仍有效时，解除仍存活子节点的绑定。
        ImplSceneGroup<T>::PrepareForRemoval();
    }

protected:
    void InitNode()
    {
        ImplCommonSceneNode<T>::InitNode();

        m_pTexture2D = new osg::Texture2D;
        m_pTexture2D->setTextureSize(1024, 1024);
        m_pTexture2D->setInternalFormat(GL_DEPTH_COMPONENT);
        m_pTexture2D->setSourceFormat(GL_DEPTH_COMPONENT);
        m_pTexture2D->setSourceType(GL_FLOAT);
        m_pTexture2D->setFilter(osg::Texture2D::MIN_FILTER, osg::Texture2D::LINEAR);
        m_pTexture2D->setFilter(osg::Texture2D::MAG_FILTER, osg::Texture2D::LINEAR);
        m_pTexture2D->setWrap(osg::Texture::WRAP_S, osg::Texture::CLAMP_TO_EDGE);
        m_pTexture2D->setWrap(osg::Texture::WRAP_T, osg::Texture::CLAMP_TO_EDGE);

        m_pCamera = new osg::Camera();
        m_pCamera->setReferenceFrame(osg::Transform::ABSOLUTE_RF);
        m_pCamera->setComputeNearFarMode(osg::Camera::DO_NOT_COMPUTE_NEAR_FAR);
        m_pCamera->setRenderTargetImplementation(osg::Camera::FRAME_BUFFER_OBJECT);
        m_pCamera->setRenderOrder(osg::Camera::PRE_RENDER);
        m_pCamera->setViewport(0, 0, 1024, 1024);
        m_pCamera->attach(osg::Camera::DEPTH_BUFFER, m_pTexture2D.get());

//        osg::Image* pImage = new osg::Image;
//        pImage->allocateImage(1024,1024,1,GL_RGBA,GL_UNSIGNED_BYTE);
//        m_pCamera->attach(osg::Camera::COLOR_BUFFER,pImage);
//        m_pCamera->setPostDrawCallback(new MyCameraPostDrawCallback(pImage));

        m_pTextureProjMatrix = new osg::Uniform(osg::Uniform::FLOAT_MAT4,"textureProjMatrix");
        m_pTextureViewMatrix = new osg::Uniform(osg::Uniform::FLOAT_MAT4,"textureViewMatrix");
        m_pHiddenColor = new osg::Uniform("hiddenColor", osg::Vec4(1.0, 0.0, 0.0, 1.0));
        m_pVisibleColor = new osg::Uniform("visibleColor", osg::Vec4(0.0, 1.0, 0.0, 1.0));
        m_pDepthTexture = new osg::Uniform("depthTexture",1);
        m_pFar = new osg::Uniform(osg::Uniform::FLOAT,"fFar");
        m_pNear = new osg::Uniform(osg::Uniform::FLOAT,"fNear");
        m_pVisualOverlay = new osg::StateSet;
        m_pVisualOverlay->setTextureAttribute(1,m_pTexture2D.get());
        m_pVisualOverlay->addUniform(m_pTextureProjMatrix.get());
        m_pVisualOverlay->addUniform(m_pTextureViewMatrix.get());
        m_pVisualOverlay->addUniform(m_pDepthTexture.get());
        m_pVisualOverlay->addUniform(m_pVisibleColor.get());
        m_pVisualOverlay->addUniform(m_pHiddenColor.get());
        m_pVisualOverlay->addUniform(m_pFar.get());
        m_pVisualOverlay->addUniform(m_pNear.get());
        m_pCamera->getOrCreateStateSet()->setDefine("VISUAL_CAMERA");

        ImplSceneGroup<T>::SetGroupNode(m_pCamera.get());
    }

    void CaptureFrameProperties() override
    {
        ImplSceneGroup<T>::CaptureFrameProperties();
        m_bFrameParameterChanged=std::exchange(m_bParameterChanged,false);
        if(m_bFrameParameterChanged)
        {
            m_frameFovy=T::m_dFovy;
            m_frameAspect=T::m_dAspect;
            m_frameIsGeoPos=T::m_bIsGeoPos;
            m_frameViewPoint=T::m_stViewPoint;
        }
    }

    /// 更新
    void UpdateNodeFrame() override
    {
        if(m_bFrameParameterChanged)
        {
            /// 设置投影矩阵
            m_pCamera->setProjectionMatrixAsPerspective(m_frameFovy,m_frameAspect,
                                                        m_frameViewPoint.fDistance*1e-4,m_frameViewPoint.fDistance);
            m_pFar->set(m_frameViewPoint.fDistance);
            m_pNear->set(float(m_frameViewPoint.fDistance*1e-4));

            osg::Vec3d eye,center,up;
            if(m_frameIsGeoPos)
            {
                Math::CMatrix local2Global = GisMath::LOCAL2GLOBAL(m_frameViewPoint.stPos.dX*DD2R,m_frameViewPoint.stPos.dY*DD2R);
                /// 计算射线方线
                Math::CVector vLocal = Math::CVecMat::VecPolar((90-m_frameViewPoint.fAzimuth)*DD2R,m_frameViewPoint.fElev*DD2R
                                                               ,m_frameViewPoint.fDistance);
                Math::CVector vGlobal=local2Global*vLocal;

                /// 将经纬度转成
                double dX,dY,dZ;
                GisMath::LBH2XYZ(m_frameViewPoint.stPos.dX*DD2R,m_frameViewPoint.stPos.dY*DD2R,m_frameViewPoint.stPos.dZ,
                                 dX,dY,dZ);

                vGlobal(0) += dX;
                vGlobal(1) += dY;
                vGlobal(2) += dZ;

                eye.set(dX,dY,dZ);
                center.set(vGlobal.GetX(),vGlobal.GetY(),vGlobal.GetZ());

                vLocal.Set(0,0,1);
                vGlobal = local2Global*vLocal;
                up.set(vGlobal.GetX(),vGlobal.GetY(),vGlobal.GetZ());
            }
            else
            {
                eye.set(m_frameViewPoint.stPos.dX,m_frameViewPoint.stPos.dY,m_frameViewPoint.stPos.dZ);
                Math::CVector vLocal = Math::CVecMat::VecPolar((90-m_frameViewPoint.fAzimuth)*DD2R,m_frameViewPoint.fElev*DD2R
                                                               ,m_frameViewPoint.fDistance);
                center.set(m_frameViewPoint.stPos.dX+vLocal.GetX(),
                           m_frameViewPoint.stPos.dY+vLocal.GetY(),
                           m_frameViewPoint.stPos.dZ+vLocal.GetZ());
                up.set(0.,0.,1.);
            }
            m_pCamera->setViewMatrixAsLookAt(eye,center,up);

            m_pTextureViewMatrix->set(m_pCamera->getViewMatrix());
            m_pTextureProjMatrix->set(m_pCamera->getProjectionMatrix());
        }

    }

    /// 增加了一个节点
    void InsertChildNode(ISceneNode* pSceneNode,osg::Node*) override
    {
        pSceneNode->AsOsgSceneNode()->BindVisualOverlay(m_pVisualOverlay.get());
    }

    /// 删除了一个节点
    void RemoveChildNode(ISceneNode* pSceneNode,osg::Node*) override
    {
        pSceneNode->AsOsgSceneNode()->UnbindVisualOverlay(m_pVisualOverlay.get());
    }

    /// 参数更新
    void ParameterChanged()SET_TRUE_NODE_UPDATE(m_bParameterChanged)
protected:
    osg::observer_ptr<osg::Camera> m_pCamera;
    osg::ref_ptr<osg::Image>       m_pImage;
    osg::ref_ptr<osg::Texture2D>   m_pTexture2D;
    osg::ref_ptr<osg::StateSet>    m_pVisualOverlay;
    osg::ref_ptr<osg::Uniform>     m_pTextureViewMatrix;
    osg::ref_ptr<osg::Uniform>     m_pTextureProjMatrix;
    osg::ref_ptr<osg::Uniform>     m_pDepthTexture;
    osg::ref_ptr<osg::Uniform>     m_pVisibleColor;
    osg::ref_ptr<osg::Uniform>     m_pHiddenColor;
    osg::ref_ptr<osg::Uniform>     m_pFar;
    osg::ref_ptr<osg::Uniform>     m_pNear;

    bool m_bParameterChanged{false};
    bool m_bFrameParameterChanged{false};
    double m_frameFovy{45.};
    double m_frameAspect{1.};
    bool m_frameIsGeoPos{true};
    SceneViewPoint m_frameViewPoint;
};

#endif // IMPL_SCENE_GROUP_H

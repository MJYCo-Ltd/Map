#ifndef IMPL_SCENE_CAMERA_GROUP_H
#define IMPL_SCENE_CAMERA_GROUP_H

#include <set>
#include <Inner/Common/ImplSceneGroup.hpp>

/**
 *  实现ISceneCameraGroup的接口
 */
template <typename T>
class ImplSceneCameraGroup:public ImplSceneGroup<T>
{
public:
    CONSTRUCTOR(ImplSceneCameraGroup,ImplSceneGroup<T>)

protected:
    void InitNode()
    {
        ImplCommonSceneNode<T>::InitNode();
        m_pCamera = new osg::Camera;
        m_pCamera->setRenderOrder( osg::Camera::NESTED_RENDER );
        m_pCamera->setComputeNearFarMode(osg::CullSettings::COMPUTE_NEAR_FAR_USING_BOUNDING_VOLUMES);
        ImplSceneGroup<T>::SetGroupNode(m_pCamera.get());
    }

    void CaptureFrameProperties() override
    {
        ImplSceneGroup<T>::CaptureFrameProperties();
        m_bFrameIndexChanged=std::exchange(m_bIndexChanged,false);
        if(m_bFrameIndexChanged)
        {
            m_frameIndex=T::m_nIndex;
        }
    }

    void UpdateNodeFrame() override
    {
        if(m_bFrameIndexChanged)
        {
            m_pCamera->getOrCreateStateSet()->setRenderBinDetails(m_frameIndex, "RenderBin" );
        }

    }

    void RenderIndexChanged()SET_TRUE_NODE_UPDATE(m_bIndexChanged)
protected:
    osg::observer_ptr<osg::Camera> m_pCamera;
    bool m_bIndexChanged{false};
    bool m_bFrameIndexChanged{false};
    int m_frameIndex{};
};

#endif // IMPL_SCENE_GROUP_H

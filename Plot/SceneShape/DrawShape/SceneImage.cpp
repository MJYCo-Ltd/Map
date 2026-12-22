#include "SceneImage.h"

CSceneImage::~CSceneImage() = default;

/// 设置QImage
void CSceneImage::SetQImage(const QImage &rImage)
{
    // 资源模块同步复制像素，本模块只接收强引用，不依赖 Qt 定义。
    auto loader=m_pSceneGraph->ResouceLoader();
    osg::ref_ptr<osg::Geometry> geometry=TryChangeToGeomerty(loader->CreateImageNode(rImage));
    std::string key=loader->FindQImageKey(rImage);
    RGBAData discardedRGBA;
    {
        std::lock_guard<std::mutex> lock(m_propertyMutex);
        m_pendingGeometry.swap(geometry);
        m_sImagePath.swap(key);
        m_stRGBAData.Swap(discardedRGBA);
        m_pendingSource=ImageSource::QImageData;
    }
    NodeChanged();
}

/// 初始化节点
void CSceneImage::InitNode()
{
    m_unStateSet |= GLOBAL_DRAW_STATE|BLEND_STATE;
    {
        std::lock_guard<std::mutex> lock(m_propertyMutex);
        m_bOpenCull=false;
    }
    ImplCommonSceneNode<IImage>::InitNode();
}

void CSceneImage::CaptureFrameProperties()
{
    ImplCommonSceneNode<IImage>::CaptureFrameProperties();
    m_frameSource=std::exchange(m_pendingSource,ImageSource::None);
    if(m_frameSource == ImageSource::File)
    {
        m_framePath=m_sImagePath;
    }
    // 仅交换所有权；被覆盖来源的像素和几何体在解锁后释放。
    m_frameRGBA.Swap(m_stRGBAData);
    m_frameGeometry.swap(m_pendingGeometry);
    m_frameImageSize=m_stImageSize;
    m_frameColor=m_stColor;
    m_bFrameStyleChanged=std::exchange(m_bStyleChanged,false);
}

void CSceneImage::UpdateNodeFrame()
{
    const ImageSource source=m_frameSource;
    std::string path=std::move(m_framePath);
    RGBAData rgba=std::move(m_frameRGBA);
    osg::ref_ptr<osg::Geometry> loaded;
    loaded.swap(m_frameGeometry);
    if(source != ImageSource::QImageData)
    {
        loaded=nullptr;
    }
    const SceneImageSize size=m_frameImageSize;
    const SceneColor color=m_frameColor;
    const bool styleChanged=m_bFrameStyleChanged;

    // 加载可能较慢，不持有属性锁；一次帧更新只消费最后一次设置。
    auto loader=m_pSceneGraph->ResouceLoader();
    switch(source)
    {
    case ImageSource::File:
        loaded=TryChangeToGeomerty(loader->CreateImageNode(path));
        break;
    case ImageSource::RGBA:
        if(rgba.ByteSize())
        {
            loaded=TryChangeToGeomerty(loader->CreateImageNode(&rgba));
        }
        break;
    case ImageSource::QImageData:
        // QImage 的独占像素和模板已经在设置时由资源模块创建。
        break;
    case ImageSource::None:
        break;
    }

    const bool sourceChanged=loaded.valid() && loaded.get() != m_pImageTemplate.get();
    if(loaded.valid())
    {
        m_pImageTemplate=loaded;
    }
    // 加载失败保留已有好图，不按旧路径回退；再次设置即可重试。
    if(!m_pImageTemplate.valid() ||
       (!sourceChanged && !styleChanged && m_pRootNode.valid()))
    {
        return;
    }

    osg::ref_ptr<osg::Geometry> instance=new osg::Geometry(
        *m_pImageTemplate,osg::CopyOp::DEEP_COPY_ARRAYS | osg::CopyOp::DEEP_COPY_STATESETS);
    osg::ref_ptr<osg::Vec4Array> colors=new osg::Vec4Array;
    colors->push_back(osg::Vec4(color.fR,color.fG,color.fB,color.fA));
    instance->setColorArray(colors.get(),osg::Array::BIND_OVERALL);

    if(size.bOutSet)
    {
        auto vertices=dynamic_cast<osg::Vec3Array*>(instance->getVertexArray());
        if(vertices && vertices->size() >= 4)
        {
            const float x=static_cast<float>(size.unWidth)*0.5f;
            const float y=static_cast<float>(size.unHeight)*0.5f;
            vertices->at(0).set(-x,-y,0);
            vertices->at(1).set(-x,y,0);
            vertices->at(2).set(x,-y,0);
            vertices->at(3).set(x,y,0);
            vertices->dirty();
            instance->dirtyBound();
        }
    }
    SetOsgNode(instance.get());
}

/// 试着变成绘制体
osg::ref_ptr<osg::Geometry> CSceneImage::TryChangeToGeomerty(osg::ref_ptr<osg::Node> pNode)
{
    if(pNode.valid())
    {
        return osg::ref_ptr<osg::Geometry>(pNode->asGeometry());
    }

    return osg::ref_ptr<osg::Geometry>();
}

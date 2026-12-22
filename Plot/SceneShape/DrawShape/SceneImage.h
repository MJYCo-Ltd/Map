#ifndef CSCENEIMAGE_H
#define CSCENEIMAGE_H

#include <Plot/SceneShape/IImage.h>
#include <Inner/ImplCommonSceneNode.hpp>
class CSceneImage:public ImplCommonSceneNode<IImage>
{
public:
    CONSTRUCTOR(CSceneImage,ImplCommonSceneNode<IImage>)
protected:
    ~CSceneImage() override;
    void ImageSizeChanged()
    {
        if(m_stImageSize) m_stImageSize.bOutSet=true;
        m_bStyleChanged=true;
        NodeChanged();
    }
    void ImagePathChanged()
    {
        m_pendingSource=ImageSource::File;
        NodeChanged();
    }
    void ImageDataChanged()
    {
        m_sImagePath=m_stRGBAData.sInnerName;
        m_pendingSource=ImageSource::RGBA;
        NodeChanged();
    }
    void SetQImage(const QImage& rImage);

    void InitNode();
    /**
     * @brief 初始化节点
     */
    void ColorChanged()
    {
        m_bStyleChanged=true;
        NodeChanged();
    }
    /**
     * @brief实现父类方法
     */
    void ShapeChanged(){}
    /**
     * @brief 重写父类
     */
    void CaptureFrameProperties() override;
    void UpdateNodeFrame() override;

    /**
     * @brief 获取影像节点
     * @return
     */
    osg::ref_ptr<osg::Geometry> TryChangeToGeomerty(osg::ref_ptr<osg::Node> pNode);

protected:
    enum class ImageSource { None, File, QImageData, RGBA };
    ImageSource m_pendingSource{ImageSource::None};
    bool m_bStyleChanged{true};
    osg::ref_ptr<osg::Geometry> m_pendingGeometry;
    ImageSource m_frameSource{ImageSource::None};
    bool m_bFrameStyleChanged{false};
    std::string m_framePath;
    RGBAData m_frameRGBA;
    SceneImageSize m_frameImageSize;
    SceneColor m_frameColor;
    osg::ref_ptr<osg::Geometry> m_frameGeometry;
    // 只保留资源模块提供的原图模板，实例样式不写回共享资源。
    osg::ref_ptr<osg::Geometry> m_pImageTemplate;
};

#endif // CSCENEIMAGE_H

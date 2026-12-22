#ifndef INTERFACE_IMAGE_HEARDER_H
#define INTERFACE_IMAGE_HEARDER_H
#include <string>
#include <mutex>
#include <utility>
#include <Plot/SceneShape/IShape.h>

class QImage;
/**
 * @brief 图片尺寸结构体
 */
struct SceneImageSize
{
    unsigned int unWidth=0u;  /// 图片宽度
    unsigned int unHeight=0u; /// 图片高度
    bool         bOutSet=false;///是否是外部设置

    bool operator == (const SceneImageSize& rOther)const
    {
        if(this == & rOther)
        {
            return (true);
        }

        return(unWidth == rOther.unWidth && unHeight == rOther.unHeight && bOutSet == rOther.bOutSet);
    }

    bool operator !=(const SceneImageSize& rOther)const
    {
        return(!this->operator==(rOther));
    }

    /// 写bool操作
    operator bool()const
    {
        return(0u !=unWidth && 0u !=unHeight);
    }
};

/**
 * @brief 场景图片类
 */
class IImage:public IShape
{
public:
    CONSTRUCTOR(IImage,IShape)
    /**
     * @brief 设置图片的大小
     */
    void SetImageSize(const SceneImageSize& stImageSize)
    {
        std::lock_guard<std::mutex> lock(m_propertyMutex);
        if(stImageSize != m_stImageSize)
        {
            m_stImageSize = stImageSize;
            ImageSizeChanged();
        }
    }
    SceneImageSize ImageSize()const{std::lock_guard<std::mutex> lock(m_propertyMutex);return(m_stImageSize);}

    /**
     * @brief 设置图片的路径
     */
    void SetImagePath(const std::string& sImagePath)
    {
        std::string path(sImagePath);
        std::lock_guard<std::mutex> lock(m_propertyMutex);
        m_sImagePath.swap(path);
        // 相同路径也可能用于切回文件来源或重试失败的加载。
        ImagePathChanged();
    }
    std::string ImagePath()const{std::lock_guard<std::mutex> lock(m_propertyMutex);return(m_sImagePath);}

    /**
     * @brief 设置内存图片
     */
    void SetRGBAData(const RGBAData& rRGBAData)
    {
        // 先完成独占复制，再发布到渲染队列。
        RGBAData snapshot(rRGBAData);
        std::lock_guard<std::mutex> lock(m_propertyMutex);
        m_stRGBAData.Swap(snapshot);
        ImageDataChanged();
    }

    /**
     * @brief 通过设置QImage设置图片内容
     * @param rImage
     */
    virtual void SetQImage(const QImage& rImage)=0;
protected:
    virtual ~IImage(){}

    /// 状态更改
    virtual void ImageSizeChanged()=0;
    virtual void ImagePathChanged()=0;
    virtual void ImageDataChanged()=0;

protected:
    // 来源、样式和待处理标志共用节点属性锁，帧内交接后再加载。
    std::string m_sImagePath;
    RGBAData    m_stRGBAData;
    SceneImageSize m_stImageSize;
};

#endif//INTERFACE_POINT_HEARDER_H

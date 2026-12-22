#ifndef RESOURCELOD_H
#define RESOURCELOD_H

#include <QImage>
#include <osg/Texture2D>
#include <osg/Node>
#include <osgText/Font>
#include <cstddef>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <tuple>

#include <Inner/ILoadResource.h>

struct CResourceModelCache;

class CResourceLod:public ILoadResouce
{
public:
    CResourceLod();
    virtual ~CResourceLod();

    /**
     * @brief 初始化路径
     */
    void InitPath(const std::string& csAppPath);
    const std::string& GetPath(){return(m_sAppPath);}

    /**
     * @brief 加载模型
     */
    osg::ref_ptr<osg::Node> LoadNode(const std::string& sModelPath,bool bIsRef,bool bRefresh);

    /**
     * @brief 加载纹理
     */
    osg::ref_ptr<osg::Texture2D> LoadTexture(const std::string& sTexturePath, bool bIsRef);
    osg::ref_ptr<osg::Texture2D> LoadTexture(osg::Image*);

    /**
     * @brief 加载字体
     */
    osg::ref_ptr<osgText::Font> LoadFont(const std::string& sFontPath,bool bIsRef);

    /**
     * @brief 加载图片
     */
    osg::ref_ptr<osg::Image> LoadImage(const std::string& sImagePath, int nWidth, int nHeight, bool bIsRef);
    osg::ref_ptr<osg::Image> LoadImage(const QImage& rQImage);
    osg::ref_ptr<osg::Image> LoadImage(const RGBAData* rImageData);

    /**
     * @brief 根据图片创建节点
     */
    osg::ref_ptr<osg::Node> CreateImageNode(const std::string& sImagePath, int nWidth, int nHeight, bool bIsRef);
    osg::ref_ptr<osg::Node> CreateImageNode(const QImage& rQImage);
    osg::ref_ptr<osg::Node> CreateImageNode(const RGBAData* rImageData);

    /**
     * @brief 根据QImage产生某一值
     * @return
     */
    virtual std::string FindQImageKey(const QImage& rQImage);

    /**
     * @brief 查找或者创建着色器
     * @return
     */
    osg::ref_ptr<osg::StateSet> GetOrCreateStateSet(unsigned enType);

    /**
     * @brief 清空不再使用的资源
     */
    void ClearNoUse();
protected:
    uint UniqueImage(const QImage& rQImage);
    osg::ref_ptr<osg::Image> LoadRGBAImage(unsigned width, unsigned height,
                                         const unsigned char* pixels,
                                         std::size_t stride, bool flipVertically);
    osg::ref_ptr<osg::Node> GetOrCreateNodeByImage(osg::Image* pImage);
    void InitSateSet(osg::StateSet* pStateSete,const std::string& sFileName);
    void LoadShader(const std::string& sGLSLPath, osg::StateSet *pStateSet);
protected:
    struct ImageLess
    {
        bool operator()(const osg::ref_ptr<osg::Image>& left,
                        const osg::ref_ptr<osg::Image>& right) const
        {
            return std::less<const osg::Image*>()(left.get(), right.get());
        }
    };

    std::recursive_mutex m_cacheMutex;
    std::mutex m_fileMutex;
    std::shared_ptr<CResourceModelCache> m_modelCache;
    std::string m_sAppPath;
    std::map<std::tuple<std::string,int,int>,osg::ref_ptr<osg::Image>> m_mapImage; /// 文件及缩放尺寸
    std::multimap<uint,osg::ref_ptr<osg::Image>>      m_mapQtImage; /// 最终像素分桶，命中仍需逐字节核对
    std::map<std::string,osg::ref_ptr<osgText::Font>>  m_mapFont;    /// 字体映射
    std::map<osg::ref_ptr<osg::Image>,osg::ref_ptr<osg::Texture2D>,ImageLess> m_mapTexture; /// 键保有源图
    std::map<osg::ref_ptr<osg::Image>,osg::ref_ptr<osg::Node>,ImageLess> m_mapImageNode; /// 键保有源图
    std::map<unsigned,osg::ref_ptr<osg::StateSet>> m_mapType2StateSets;
};

#endif // RESOURCELOD_H

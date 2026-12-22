#include <QImage>
#include <osgDB/FileNameUtils>
#include <osgEarth/Shaders>
#include <osgEarth/VirtualProgram>
#include <VersionMathCommon.h>
#include <osg/PolygonMode>
#include <osg/CullFace>
#include <osg/Depth>
#include <osg/BlendFunc>
#include <osgEarth/GLUtils>
#include <osg/PointSprite>
#include <osg/PolygonOffset>
#include <osgViewer/View>
#include <SceneGraph/SceneType.h>
#include <osg/Geometry>
#include <cstring>
#include <limits>
#include "ResourceLod.h"

namespace
{
/// 按最终目标行顺序计算摘要，忽略源行的填充字节。
uint HashRGBAPixels(unsigned width, unsigned height, const unsigned char* pixels,
                    std::size_t stride, bool flipVertically)
{
    const std::size_t rowBytes = static_cast<std::size_t>(width) * 4;
    uint hash = (2166136261u ^ width) * 16777619u;
    hash = (hash ^ height) * 16777619u;
    for(unsigned y = 0; y < height; ++y)
    {
        const unsigned sourceY = flipVertically ? height - 1 - y : y;
        const unsigned char* row = pixels + stride * sourceY;
        for(std::size_t x = 0; x < rowBytes; ++x)
        {
            hash = (hash ^ row[x]) * 16777619u;
        }
    }
    return hash;
}
}

class ViewPortChanged:public osg::StateSet::Callback
{
public:
    ViewPortChanged(osg::Uniform* pUniform):cameraSize(pUniform){}

    /// 回调函数
    void operator() (osg::StateSet*, osg::NodeVisitor*nv)
    {
        if(nv)
        {
            auto eventVisitor = nv->asEventVisitor();
            if(eventVisitor)
            {
                osgViewer::View* view = dynamic_cast<osgViewer::View*>(eventVisitor->getActionAdapter());
                osg::Camera* camera = (view!=0) ? view->getCamera() : 0;

                auto pViewPort = camera->getViewport();
                if(pViewPort)
                {
                    osg::Vec2 size(pViewPort->width(),pViewPort->height());
                    cameraSize->set(size);
                }
            }
        }
    }
private:
    osg::ref_ptr<osg::Uniform> cameraSize;
};

/// 根据类型创建渲染状态
osg::ref_ptr<osg::StateSet> CResourceLod::GetOrCreateStateSet(unsigned unType)
{
    if(0 == unType)
    {
        return(nullptr);
    }

    std::unique_lock<std::recursive_mutex> lock(m_cacheMutex);
    auto pFindone = m_mapType2StateSets.find(unType);
    if(m_mapType2StateSets.end() != pFindone)
    {
        return(pFindone->second);
    }
    else
    {
        lock.unlock();
        osg::ref_ptr<osg::StateSet> pStateSet=new osg::StateSet;

        /// 开启光照
        if(unType & LIGHTING_STATE)
        {
            osgEarth::GLUtils::setLighting(pStateSet, osg::StateAttribute::ON);
        }
        else
        {
            osgEarth::GLUtils::setLighting(pStateSet, osg::StateAttribute::OFF);
        }

        /// 如果透明开启
        if(unType & BLEND_STATE)
        {
            pStateSet->setAttributeAndModes( new osg::BlendFunc, osg::StateAttribute::ON );
            pStateSet->setRenderingHint(osg::StateSet::TRANSPARENT_BIN);
        }

        /// 如果开启多边形偏移
        if(unType & POLYGON_OFFSET_STATE)
        {
            pStateSet->setAttributeAndModes(new osg::PolygonOffset(-1.f,-1.f));
        }

        /// 开启画面模式
        if(unType & FACE_STATE)
        {
            pStateSet->setAttributeAndModes(
                        new osg::PolygonMode(osg::PolygonMode::FRONT_AND_BACK,osg::PolygonMode::FILL));
        }

        /// 开启画线模式
        if(unType &LINE_STATE)
        {
            pStateSet->setAttributeAndModes(
                        new osg::PolygonMode(osg::PolygonMode::FRONT_AND_BACK,osg::PolygonMode::LINE));
        }

        if(unType & CULL_BACK)
        {
            pStateSet->setAttributeAndModes(new osg::CullFace);
        }

        if(unType & DONT_WRIT_DEPTH)
        {
            auto pDepth = new osg::Depth;
            pDepth->setWriteMask(false);
            pStateSet->setAttribute(pDepth);
        }

        /// 添加全局着色器
        if(unType & GLOBAL_DRAW_STATE)
        {
            LoadShader("GLSL/Global.glsl",pStateSet.get());
        }

        /// 添加闪烁着色器
        if(unType & FLASH_DRAW_STATE)
        {
            LoadShader("GLSL/Flash.glsl",pStateSet.get());
        }

        /// 添加大气着色器
        if(unType & ATMOSPHERE_DRAW_STATE)
        {
            LoadShader("GLSL/Atmosphere.glsl",pStateSet.get());
        }

        /// 添加点着色器
        if(unType & POINT_DRAW_STATE)
        {
            LoadShader("GLSL/Point.glsl",pStateSet.get());
        }

        /// 添加线着色器
        if(unType & LINE_DRAW_STATE)
        {
            LoadShader("GLSL/Line.glsl",pStateSet.get());
        }

        /// 添加脉冲波着色器
        if(unType & PULSE_DRAW_STATE)
        {
            LoadShader("GLSL/Pulse.glsl",pStateSet.get());
        }

        /// 添加恒星着色器
        if(unType & STAR_DRAW_STATE)
        {
            LoadShader("GLSL/Star.glsl",pStateSet.get());
        }

        /// 添加太空着色器
        if(unType & SPACEENV_STATE)
        {
            LoadShader("GLSL/SpaceEnv.glsl",pStateSet.get());
        }

        /// 添加冯氏光照着色器
        if(unType & PHONGLIGHTING_STATE)
        {
            LoadShader("GLSL/PhongLighting.glsl",pStateSet.get());
        }

        /// 添加视域分析着色器
        if(unType & VISUAL_STATE)
        {
            LoadShader("GLSL/Visual.glsl",pStateSet.get());
        }

        /// 添加平定模型着色器
        if(unType & FLAT_STATE)
        {
            LoadShader("GLSL/Flat.glsl",pStateSet.get());
        }

        if(unType &DEPTH_TEST_OFF)
        {
            pStateSet->setMode(GL_DEPTH_TEST,osg::StateAttribute::OFF);
        }
        lock.lock();
        return m_mapType2StateSets.emplace(unType,pStateSet).first->second;
    }
}

/// 展示标识与内存缓存使用相同的最终像素摘要，摘要不承担判等。
uint CResourceLod::UniqueImage(const QImage& rQImage)
{
    const QImage image = rQImage.convertToFormat(QImage::Format_RGBA8888);
    if(image.isNull())
    {
        return 0;
    }

    return HashRGBAPixels(static_cast<unsigned>(image.width()),
                          static_cast<unsigned>(image.height()),image.constBits(),
                          static_cast<std::size_t>(image.bytesPerLine()),true);
}

/// 将QImage转成OsgImage
osg::ref_ptr<osg::Image> CResourceLod::LoadImage(const QImage &rQImage)
{
    if(rQImage.isNull())
    {
        return nullptr;
    }

    const QImage image = rQImage.convertToFormat(QImage::Format_RGBA8888);
    if(image.isNull())
    {
        return nullptr;
    }
    return LoadRGBAImage(static_cast<unsigned>(image.width()),
                         static_cast<unsigned>(image.height()),image.constBits(),
                         static_cast<std::size_t>(image.bytesPerLine()),true);
}

/// 将根据内存中的数据构建图片
osg::ref_ptr<osg::Image> CResourceLod::LoadImage(const RGBAData *rImageData)
{
    if(!rImageData || rImageData->ByteSize() == 0)
    {
        return nullptr;
    }

    return LoadRGBAImage(rImageData->unWidth,rImageData->unHeight,
                         rImageData->pRGBAData,
                         static_cast<std::size_t>(rImageData->unWidth) * 4,
                         rImageData->bFlipVertically);
}

/// 所有内存来源统一复制最终像素，名称和短摘要均不能单独判定命中。
osg::ref_ptr<osg::Image> CResourceLod::LoadRGBAImage(
    unsigned width, unsigned height, const unsigned char* pixels,
    std::size_t stride, bool flipVertically)
{
    if(!pixels || width == 0 || height == 0
        || width > static_cast<unsigned>((std::numeric_limits<int>::max)())
        || height > static_cast<unsigned>((std::numeric_limits<int>::max)())
        || width > (std::numeric_limits<unsigned int>::max)() / 4u / height)
    {
        return nullptr;
    }

    const std::size_t rowBytes = static_cast<std::size_t>(width) * 4;
    if(stride < rowBytes
        || (height > 1 && stride > ((std::numeric_limits<std::size_t>::max)() - rowBytes) / (height - 1)))
    {
        return nullptr;
    }
    const std::size_t byteSize = rowBytes * height;
    const uint hash = HashRGBAPixels(width,height,pixels,stride,flipVertically);

    std::lock_guard<std::recursive_mutex> lock(m_cacheMutex);
    const auto bucket = m_mapQtImage.equal_range(hash);
    for(auto found = bucket.first; found != bucket.second; ++found)
    {
        const auto& image = found->second;
        if(image.valid() && image->s() == static_cast<int>(width)
            && image->t() == static_cast<int>(height) && image->r() == 1
            && image->getPixelFormat() == GL_RGBA
            && image->getDataType() == GL_UNSIGNED_BYTE
            && image->getTotalSizeInBytes() == byteSize && image->data())
        {
            bool samePixels = true;
            for(unsigned y = 0; y < height; ++y)
            {
                const unsigned sourceY = flipVertically ? height - 1 - y : y;
                if(std::memcmp(image->data(0,static_cast<int>(y)),
                               pixels + stride * sourceY,rowBytes) != 0)
                {
                    samePixels = false;
                    break;
                }
            }
            if(samePixels)
            {
                return image;
            }
        }
    }

    osg::ref_ptr<osg::Image> image = new osg::Image;
    image->allocateImage(static_cast<int>(width),static_cast<int>(height),1,
                         GL_RGBA,GL_UNSIGNED_BYTE,1);
    if(!image->data())
    {
        return nullptr;
    }
    for(unsigned y = 0; y < height; ++y)
    {
        const unsigned sourceY = flipVertically ? height - 1 - y : y;
        std::memcpy(image->data(0,static_cast<int>(y)),
                    pixels + stride * sourceY,rowBytes);
    }
    m_mapQtImage.emplace(hash,image);
    return image;
}
/// 将图片转成节点 begin
osg::ref_ptr<osg::Node> CResourceLod::CreateImageNode(const QImage& rQImage)
{
    auto image = LoadImage(rQImage);
    return GetOrCreateNodeByImage(image.get());
}

osg::ref_ptr<osg::Node> CResourceLod::CreateImageNode(const RGBAData *rImageData)
{
    auto image = LoadImage(rImageData);
    return GetOrCreateNodeByImage(image.get());
}

/// 根据
std::string CResourceLod::FindQImageKey(const QImage &rQImage)
{
    if(rQImage.isNull())
    {
        return std::string();
    }
    return QString("%1x%2_%3_QImage")
        .arg(rQImage.width()).arg(rQImage.height()).arg(UniqueImage(rQImage))
        .toStdString();
}

osg::ref_ptr<osg::Node> CResourceLod::CreateImageNode(const std::string &sImagePath,int nWidth,int nHeight,bool bIsRef)
{
    auto image = LoadImage(sImagePath,nWidth,nHeight,bIsRef);
    return GetOrCreateNodeByImage(image.get());
}
/// 将图片转成节点 end

/// 根据图片创建节点
osg::ref_ptr<osg::Node> CResourceLod::GetOrCreateNodeByImage(osg::Image* pImage)
{
    if(nullptr == pImage)
    {
        return(nullptr);
    }

    osg::ref_ptr<osg::Image> source = pImage;
    std::lock_guard<std::recursive_mutex> lock(m_cacheMutex);
    auto pFind = m_mapImageNode.find(source);
    if(m_mapImageNode.end()!= pFind)
    {
        return(pFind->second);
    }
    else
    {
        auto pVertexColor = new osg::Vec4Array(1);
        auto pVertexArray = new osg::Vec3Array(4);
        auto pTexCoordArray = new osg::Vec2Array(4);
        auto pNormals = new osg::Vec3Array(osg::Array::BIND_OVERALL);

        auto pDrawArray = new osg::DrawArrays(GL_TRIANGLE_STRIP,0,4);
        osg::ref_ptr<osg::Geometry> pGeometry = new osg::Geometry;
        pGeometry->setDataVariance(osg::Object::DYNAMIC);

        pVertexColor->at(0).set(1.f,1.f,1.f,1.f);
        pNormals->push_back(osg::Vec3f(0.f,0.f,1.f));
        pGeometry->setNormalArray(pNormals);

        pGeometry->addPrimitiveSet(pDrawArray);
        pGeometry->setTexCoordArray(0,pTexCoordArray);
        pGeometry->setVertexArray(pVertexArray);
        pGeometry->setColorArray(pVertexColor,osg::Array::BIND_OVERALL);

        pTexCoordArray->at(1).set(0,1);
        pTexCoordArray->at(2).set(1,0);
        pTexCoordArray->at(3).set(1,1);

        auto pTexture = LoadTexture(source.get());

        const float nX = static_cast<float>(pImage->s()) * 0.5f;
        const float nY = static_cast<float>(pImage->t()) * 0.5f;

        pVertexArray->at(0).set(-nX,-nY,0);
        pVertexArray->at(1).set(-nX,nY,0);
        pVertexArray->at(2).set(nX,-nY,0);
        pVertexArray->at(3).set(nX,nY,0);

        pGeometry->getOrCreateStateSet()->setTextureAttribute(0,pTexture.get());
        osg::ref_ptr<osg::Node> node = pGeometry.get();
        m_mapImageNode[source] = node;
        return node;
    }
}

/// 初始化状态信息
void CResourceLod::InitSateSet(osg::StateSet* pStateSete,const std::string& sFileName)
{
    if(sFileName == "Flash.glsl")
    {
        pStateSete->getOrCreateUniform("flashStartTime",osg::Uniform::FLOAT)->set((float)osg::Timer::instance()->time_s());
        pStateSete->getOrCreateUniform("flashDurTime",osg::Uniform::FLOAT)->set(.5f);
        pStateSete->getOrCreateUniform("flashIntervalTime",osg::Uniform::FLOAT)->set(1.f);
        pStateSete->getOrCreateUniform("flashColor",osg::Uniform::FLOAT_VEC4)->set(osg::Vec4(1.f,0.f,0.f,1.f));
    }
    else if(sFileName == "Atmosphere.glsl")
    {
        osgEarth::VirtualProgram* vp = osgEarth::VirtualProgram::getOrCreate(pStateSete);
        if(nullptr != vp)
        {
            vp->setInheritShaders(false);
        }
        pStateSete->setRenderingHint(osg::StateSet::DEFAULT_BIN);
        pStateSete->setRenderBinDetails( -1, "RenderBin" );
        pStateSete->setAttributeAndModes( new osg::BlendFunc(GL_ONE,GL_ONE), osg::StateAttribute::ON );

        pStateSete->getOrCreateUniform("oe_sky_exposure", osg::Uniform::FLOAT)->set(1.f);
    }
    else if(sFileName == "Point.glsl")
    {
        pStateSete->getOrCreateUniform("pointSize",osg::Uniform::FLOAT)->set(1.0f);
        pStateSete->setMode(GL_VERTEX_PROGRAM_POINT_SIZE,1);
        auto pSprite = new osg::PointSprite();
        pSprite->setCoordOriginMode(osg::PointSprite::LOWER_LEFT);
        pStateSete->setTextureAttributeAndModes(0, pSprite, osg::StateAttribute::ON);
    }
    else if(sFileName == "Line.glsl")
    {
        osgEarth::VirtualProgram* vp = osgEarth::VirtualProgram::get(pStateSete);
        if(nullptr != vp)
        {
            vp->addBindAttribLocation("Line_prev_point",osg::Drawable::ATTRIBUTE_6);
            vp->addBindAttribLocation("Line_next_point",osg::Drawable::ATTRIBUTE_7);
        }

        pStateSete->getOrCreateUniform("LineWidth",osg::Uniform::FLOAT)->set(1.0f);
        pStateSete->getOrCreateUniform("LineStipplePattern",osg::Uniform::INT)->set(0xFFFF);
        pStateSete->getOrCreateUniform("LineStippleFactor",osg::Uniform::INT)->set(1);
        pStateSete->getOrCreateUniform("cameraSize",osg::Uniform::FLOAT_VEC2);
        pStateSete->setEventCallback(new ViewPortChanged(pStateSete->getUniform("cameraSize")));
    }
    else if(sFileName == "Pulse.glsl")
    {
        pStateSete->getOrCreateUniform("bIsOut",osg::Uniform::BOOL)->set(true);
        pStateSete->getOrCreateUniform("fPulseStartTime",osg::Uniform::FLOAT)->set((float)osg::Timer::instance()->time_s());
        pStateSete->getOrCreateUniform("fPulseIntervalTime",osg::Uniform::FLOAT)->set(1.f);
        pStateSete->getOrCreateUniform("fPulseStep",osg::Uniform::FLOAT)->set(.1f);
    }
}

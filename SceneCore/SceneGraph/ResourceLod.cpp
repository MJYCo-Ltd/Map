#include <osgDB/FileNameUtils>
#include <osgDB/ReadFile>
#include <osg/Group>
#include <osg/observer_ptr>
#include <osgUtil/MeshOptimizers>
#include <osg/ProxyNode>
#include <osgEarth/Shaders>
#include <osgEarth/MapNode>
#include <osgEarth/Lighting>
#include <osgEarth/Utils>
#include <osgEarth/VirtualProgram>
#include <QTextCodec>
#include <QFileInfo>
#include <ISceneCore.h>
#include <condition_variable>
#include "ResourceLod.h"

/// 模型缓存独立同步，磁盘读取不占用其他资源的缓存锁。
struct CResourceModelCache
{
    struct Entry
    {
        osg::ref_ptr<osg::Node> node;
        // 地图由活动图、候选和退役队列保活，缓存只保存原始根的弱索引。
        osg::observer_ptr<osg::Node> mapRoot;
        bool earth = false;
        bool loading = true;

        osg::ref_ptr<osg::Node> GetNode() const
        {
            if(!earth)
            {
                return node;
            }
            osg::ref_ptr<osg::Node> root;
            mapRoot.lock(root);
            return root;
        }
    };

    std::mutex mutex;
    std::condition_variable changed;
    bool active = true;
    std::map<std::string,std::shared_ptr<Entry>> nodes;
};

class MyProxyNode:public osg::ProxyNode
{
public:
    MyProxyNode(const std::shared_ptr<CResourceModelCache>& cache,
                const std::shared_ptr<CResourceModelCache::Entry>& entry,
                const std::string& sModelPath):
        m_cache(cache),m_entry(entry),m_sModelPath(sModelPath)
    {
        setFileName(0,sModelPath);
        setCenterMode(UNION_OF_BOUNDING_SPHERE_AND_USER_DEFINED);
        setRadius(100.f);
    }

    virtual bool addChild(osg::Node *child) override
    {
        if(!child)
        {
            return false;
        }

        osg::ref_ptr<MyProxyNode> keepAlive(this);
        std::lock_guard<std::mutex> childLock(m_childMutex);
        osg::ref_ptr<osg::Node> loaded = child;
        osgEarth::GenerateGL3LightingUniforms generateUniforms;
        loaded->accept(generateUniforms);
        if(!osg::ProxyNode::addChild(loaded.get()))
        {
            return false;
        }

        auto cache = m_cache.lock();
        auto entry = m_entry.lock();
        if(cache && entry)
        {
            std::lock_guard<std::mutex> lock(cache->mutex);
            auto found = cache->nodes.find(m_sModelPath);
            // 刷新或清理后到达的旧回调不能覆盖当前结果。
            if(cache->active && found != cache->nodes.end()
                && found->second == entry && entry->node.get() == this)
            {
                entry->node = loaded;
            }
        }
        return true;
    }

protected :
    virtual ~MyProxyNode() {}
private:
    std::weak_ptr<CResourceModelCache> m_cache;
    std::weak_ptr<CResourceModelCache::Entry> m_entry;
    std::mutex m_childMutex;
    std::string   m_sModelPath;
};

/// 初始化路径
CResourceLod::CResourceLod():m_modelCache(std::make_shared<CResourceModelCache>())
{
}

CResourceLod::~CResourceLod()
{
    std::lock_guard<std::mutex> lock(m_modelCache->mutex);
    m_modelCache->active = false;
    m_modelCache->nodes.clear();
    m_modelCache->changed.notify_all();
}

void CResourceLod::InitPath(const std::string &csAppPath)
{
    std::lock_guard<std::recursive_mutex> lock(m_cacheMutex);
    m_sAppPath = csAppPath;
}

/// 加载模型
osg::ref_ptr<osg::Node> CResourceLod::LoadNode(const std::string &sModelPath, bool bIsRef, bool bRefresh)
{
    if(sModelPath.empty())
    {
        return nullptr;
    }

    std::string modelPath;
    {
        std::lock_guard<std::recursive_mutex> lock(m_cacheMutex);
        modelPath = bIsRef ? m_sAppPath + sModelPath : sModelPath;
    }

    if(!QFileInfo::exists(QString::fromLocal8Bit(Convert2Local(modelPath).c_str())))
    {
        return(nullptr);
    }

    auto fileExten = osgDB::getLowerCaseFileExtension(modelPath);
    if(fileExten == "fbx" || fileExten == "obj" || fileExten == "glb")
    {
        modelPath = Convert2Utf8(modelPath);
        modelPath +=".ass";
    }
    else
    {
        modelPath = Convert2Local(modelPath);
    }
    auto cache = m_modelCache;
    auto entry = std::make_shared<CResourceModelCache::Entry>();
    entry->earth = fileExten == "earth";
    {
        std::unique_lock<std::mutex> lock(cache->mutex);
        if(entry->earth)
        {
            // 每次地图请求顺带回收过期索引，无需等待 ClearNoUse。
            for(auto one = cache->nodes.begin(); one != cache->nodes.end();)
            {
                const auto& current = one->second;
                if(current->earth && !current->loading && !current->mapRoot.valid())
                {
                    one = cache->nodes.erase(one);
                }
                else
                {
                    ++one;
                }
            }
        }
        for(;;)
        {
            if(!cache->active)
            {
                return nullptr;
            }
            auto found = cache->nodes.find(modelPath);
            if(entry->earth && found != cache->nodes.end() && found->second->loading)
            {
                // 同路径正在读取时合并请求，刷新调用也复用这一轮读取。
                bRefresh = false;
                cache->changed.wait(lock);
                continue;
            }
            if(bRefresh || found == cache->nodes.end())
            {
                if(found != cache->nodes.end())
                {
                    if(entry->earth)
                    {
                        entry->mapRoot = found->second->mapRoot;
                    }
                    else
                    {
                        entry->node = found->second->node;
                    }
                }
                cache->nodes[modelPath] = entry;
                break;
            }
            if(found->second->loading)
            {
                cache->changed.wait(lock);
                continue;
            }
            auto cached = found->second->GetNode();
            if(cached.valid())
            {
                return cached;
            }
            cache->nodes.erase(found);
        }
    }

    osg::ref_ptr<osg::Node> loaded;
    if(fileExten == "earth")
    {
        loaded = osgDB::readNodeFile(modelPath);
    }
    else
    {
        loaded = new MyProxyNode(cache,entry,modelPath);
    }

    {
        std::lock_guard<std::mutex> lock(cache->mutex);
        auto found = cache->nodes.find(modelPath);
        if(cache->active && found != cache->nodes.end() && found->second == entry)
        {
            if(loaded.valid())
            {
                if(entry->earth)
                {
                    entry->mapRoot = loaded.get();
                }
                else
                {
                    entry->node = loaded;
                }
            }
            entry->loading = false;
            if(!entry->GetNode().valid())
            {
                cache->nodes.erase(found);
            }
        }
        cache->changed.notify_all();
    }
    return loaded;
}

/// 加载纹理
osg::ref_ptr<osg::Texture2D> CResourceLod::LoadTexture(const std::string &sTexturePath,bool bIsRef)
{
    auto image = LoadImage(sTexturePath,0,0,bIsRef);
    return LoadTexture(image.get());
}

/// 通过图片加载纹理
osg::ref_ptr<osg::Texture2D> CResourceLod::LoadTexture(osg::Image* pImage)
{
    if(nullptr == pImage)
    {
        return(nullptr);
    }

    osg::ref_ptr<osg::Image> source = pImage;
    std::lock_guard<std::recursive_mutex> lock(m_cacheMutex);
    auto pFindOne = m_mapTexture.find(source);
    if(m_mapTexture.end() != pFindOne)
    {
        return(pFindOne->second);
    }
    else
    {
        osg::ref_ptr<osg::Texture2D> pTexture = new osg::Texture2D;
        pTexture->setImage(source.get());
        pTexture->setUnRefImageDataAfterApply(false);
        pTexture->setFilter(osg::Texture::MIN_FILTER, osg::Texture::LINEAR);
        pTexture->setFilter(osg::Texture::MAG_FILTER, osg::Texture::LINEAR);
        pTexture->setResizeNonPowerOfTwoHint(false);

        m_mapTexture[source] = pTexture;
        return(pTexture);
    }
}

/// 加载字体
osg::ref_ptr<osgText::Font> CResourceLod::LoadFont(const std::string &sFontPath, bool bIsRef)
{
    if(sFontPath.empty())
    {
        return nullptr;
    }

    std::string fontPath;
    {
        std::lock_guard<std::recursive_mutex> lock(m_cacheMutex);
        fontPath = bIsRef ? m_sAppPath + sFontPath : sFontPath;
        auto found = m_mapFont.find(fontPath);
        if(found != m_mapFont.end())
        {
            return found->second;
        }
    }

    std::lock_guard<std::mutex> fileLock(m_fileMutex);
    {
        std::lock_guard<std::recursive_mutex> lock(m_cacheMutex);
        auto found = m_mapFont.find(fontPath);
        if(found != m_mapFont.end())
        {
            return found->second;
        }
    }

    osg::ref_ptr<osgText::Font> font = osgText::readFontFile(fontPath);
    if(font.valid())
    {
        std::lock_guard<std::recursive_mutex> lock(m_cacheMutex);
        return m_mapFont.emplace(fontPath,font).first->second;
    }
    return nullptr;
}

/// 读取图片
osg::ref_ptr<osg::Image> CResourceLod::LoadImage(const std::string &sImagePath, int nWidth, int nHeight, bool bIsRef)
{
    if(sImagePath.empty() || nWidth < 0 || nHeight < 0)
    {
        return nullptr;
    }

    std::string imagePath;
    {
        std::lock_guard<std::recursive_mutex> lock(m_cacheMutex);
        imagePath = bIsRef ? m_sAppPath + sImagePath : sImagePath;
    }

    const bool scale = nWidth > 0 && nHeight > 0;
    const auto key = std::make_tuple(imagePath,scale ? nWidth : 0,scale ? nHeight : 0);
    {
        std::lock_guard<std::recursive_mutex> lock(m_cacheMutex);
        auto found = m_mapImage.find(key);
        if(found != m_mapImage.end())
        {
            return found->second;
        }
    }

    std::lock_guard<std::mutex> fileLock(m_fileMutex);
    {
        std::lock_guard<std::recursive_mutex> lock(m_cacheMutex);
        auto found = m_mapImage.find(key);
        if(found != m_mapImage.end())
        {
            return found->second;
        }
    }

    osg::ref_ptr<osg::Image> image = osgDB::readImageFile(imagePath);
    if(!image.valid() || !image->data() || image->s() <= 0 || image->t() <= 0)
    {
        return nullptr;
    }
    if(scale)
    {
        image->scaleImage(nWidth,nHeight,image->r());
        if(!image->data() || image->s() != nWidth || image->t() != nHeight)
        {
            return nullptr;
        }
    }

    std::lock_guard<std::recursive_mutex> lock(m_cacheMutex);
    return m_mapImage.emplace(key,image).first->second;
}
#include<QDebug>
/// 加载virtualProgram
void CResourceLod::LoadShader(const std::string& sGLSLPath,osg::StateSet* pStateSet)
{
    if(sGLSLPath.npos != sGLSLPath.find("GLSL"))
    {
        std::string glslPath;
        {
            std::lock_guard<std::recursive_mutex> lock(m_cacheMutex);
            glslPath = m_sAppPath + sGLSLPath;
        }
        osgEarth::Util::Shaders shader;

        /// 创建方程
        auto pVirtualProgram = osgEarth::VirtualProgram::getOrCreate(pStateSet);
        shader.load(pVirtualProgram,glslPath);
        InitSateSet(pStateSet,osgDB::getSimpleFileName(glslPath));
    }
}

template <typename T>
void ClearMap(T& value)
{
    for(auto one = value.begin();one != value.end();)
    {
        if(!one->second.valid() || 2 > one->second->referenceCount())
        {
            one = value.erase(one);
        }
        else
        {
            ++one;
        }
    }
}

/// 清空不再使用资源
void CResourceLod::ClearNoUse()
{
    {
        std::lock_guard<std::mutex> lock(m_modelCache->mutex);
        for(auto one = m_modelCache->nodes.begin(); one != m_modelCache->nodes.end();)
        {
            const auto& entry = one->second;
            if(!entry->loading &&
               (entry->earth ? !entry->mapRoot.valid() :
                (!entry->node.valid() || entry->node->referenceCount() < 2)))
            {
                one = m_modelCache->nodes.erase(one);
            }
            else
            {
                ++one;
            }
        }
    }

    std::lock_guard<std::recursive_mutex> lock(m_cacheMutex);
    // 先释放消费方，再释放纹理与源图，一次清理即可回收整条闲置依赖链。
    ClearMap(m_mapImageNode);
    ClearMap(m_mapType2StateSets);
    ClearMap(m_mapTexture);
    ClearMap(m_mapImage);
    ClearMap(m_mapQtImage);
    ClearMap(m_mapFont);
}

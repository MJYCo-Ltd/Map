#include <array>
#include <atomic>
#include <iostream>
#include <memory>
#include <thread>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QTemporaryDir>
#include <osg/Group>
#include <osg/Image>
#include <osg/ProxyNode>
#include <osg/StateSet>
#include <osg/observer_ptr>
#include <osgDB/ReadFile>
#include <osgDB/WriteFile>
#include <SceneGraph/SceneType.h>
#include "SceneCore/SceneGraph/ResourceLod.h"

bool TestResourceCache()
{
    bool passed = true;
    const auto expect = [&passed](bool condition,const char* message) {
        if(!condition)
        {
            passed = false;
            std::cerr << "FAIL: " << message << std::endl;
        }
        return condition;
    };

    QTemporaryDir directory;
    if(!expect(directory.isValid(),"create resource-cache temporary directory"))
    {
        return false;
    }
    const QDir root(directory.path());
    const QString firstPath = root.filePath("first.png");
    const QString secondPath = root.filePath("second.png");
    QImage firstPixels(8,6,QImage::Format_RGBA8888);
    QImage secondPixels(8,6,QImage::Format_RGBA8888);
    firstPixels.fill(qRgba(211,31,47,255));
    secondPixels.fill(qRgba(19,173,83,255));
    if(!expect(firstPixels.save(firstPath) && secondPixels.save(secondPath),
        "write local resource-cache image fixtures"))
    {
        return false;
    }
    const std::string first = firstPath.toStdString();
    const std::string second = secondPath.toStdString();
    CResourceLod resources;
    resources.InitPath((directory.path() + "/").toStdString());

    {
        auto original = resources.LoadImage(first,0,0,false);
        auto relative = resources.LoadImage("first.png",0,0,true);
        auto scaled = resources.LoadImage(first,4,3,false);
        auto differentlyScaled = resources.LoadImage(first,2,5,false);
        auto other = resources.LoadImage(second,0,0,false);
        if(!expect(original.valid() && relative.valid() && scaled.valid() &&
            differentlyScaled.valid() && other.valid(),"load local images and scaled variants"))
        {
            return false;
        }
        expect(original == relative,"relative and absolute image paths must reuse the same entry");
        expect(original->s() == 8 && original->t() == 6 &&
            scaled->s() == 4 && scaled->t() == 3 &&
            differentlyScaled->s() == 2 && differentlyScaled->t() == 5,
            "image scale keys must preserve each requested size");
        expect(original != scaled && scaled != differentlyScaled && original != other,
            "different image paths and scale keys must remain independent");
        expect(original->data()[0] != other->data()[0],
            "different local files must retain their own pixels");

        CResourceLod otherScene;
        auto isolatedImage = otherScene.LoadImage(first,0,0,false);
        auto texture = resources.LoadTexture(original.get());
        auto isolatedTexture = otherScene.LoadTexture(isolatedImage.get());
        auto state = resources.GetOrCreateStateSet(BLEND_STATE);
        auto isolatedState = otherScene.GetOrCreateStateSet(BLEND_STATE);
        auto node = resources.CreateImageNode(first,0,0,false);
        auto isolatedNode = otherScene.CreateImageNode(first,0,0,false);
        expect(isolatedImage.valid() && isolatedImage != original &&
            texture.valid() && isolatedTexture.valid() && texture != isolatedTexture &&
            state.valid() && isolatedState.valid() && state != isolatedState &&
            node.valid() && isolatedNode.valid() && node != isolatedNode,
            "scene resource managers must isolate images, textures, states and image nodes");
    }
    resources.ClearNoUse();

    {
        // 每个线程只写自己的结果；所有断言在 join 后执行。
        struct Result
        {
            osg::ref_ptr<osg::Image> image;
            osg::ref_ptr<osg::Texture2D> texture;
            osg::ref_ptr<osg::Node> node;
            osg::ref_ptr<osg::StateSet> state;
            bool stable{true};
        };
        std::array<Result,4> results;
        std::array<std::thread,4> workers;
        std::atomic<bool> start{false};
        for(unsigned index = 0; index != workers.size(); ++index)
        {
            workers[index] = std::thread([&,index] {
                while(!start.load())
                {
                    std::this_thread::yield();
                }
                const std::string& path = index == 2 ? second : first;
                const int width = index == 3 ? 2 : 4;
                const int height = index == 3 ? 5 : 3;
                Result& result = results[index];
                for(unsigned repeat = 0; repeat != 24; ++repeat)
                {
                    auto image = resources.LoadImage(path,width,height,false);
                    auto texture = resources.LoadTexture(image.get());
                    auto node = resources.CreateImageNode(path,width,height,false);
                    auto state = resources.GetOrCreateStateSet(BLEND_STATE);
                    if(repeat == 0)
                    {
                        result.image = image;
                        result.texture = texture;
                        result.node = node;
                        result.state = state;
                    }
                    result.stable = result.stable && image.valid() && texture.valid() &&
                        node.valid() && state.valid() && image == result.image &&
                        texture == result.texture && node == result.node && state == result.state;
                }
            });
        }
        std::thread cleaner([&] {
            while(!start.load())
            {
                std::this_thread::yield();
            }
            for(unsigned repeat = 0; repeat != 100; ++repeat)
            {
                resources.ClearNoUse();
                std::this_thread::yield();
            }
        });
        start.store(true);
        for(auto& worker : workers)
        {
            worker.join();
        }
        cleaner.join();
        for(const auto& result : results)
        {
            expect(result.stable,"concurrent loading and cleanup must preserve held resources");
        }
        expect(results[0].image == results[1].image &&
            results[0].texture == results[1].texture &&
            results[0].node == results[1].node &&
            results[0].state == results[1].state,
            "concurrent identical keys must share the same cached resources");
        expect(results[0].image != results[2].image &&
            results[0].image != results[3].image &&
            results[0].node != results[2].node &&
            results[0].node != results[3].node,
            "concurrent different paths and sizes must not share image entries");
        if(results[3].image.valid())
        {
            expect(results[3].image->s() == 2 && results[3].image->t() == 5,
                "concurrent scaled image must retain its requested dimensions");
        }
    }
    resources.ClearNoUse();

    {
        osg::observer_ptr<osg::Image> imageGuard;
        osg::observer_ptr<osg::Texture2D> textureGuard;
        osg::observer_ptr<osg::Node> nodeGuard;
        osg::observer_ptr<osg::StateSet> stateGuard;
        {
            auto image = resources.LoadImage(first,0,0,false);
            auto texture = resources.LoadTexture(image.get());
            auto node = resources.CreateImageNode(first,0,0,false);
            auto state = resources.GetOrCreateStateSet(BLEND_STATE);
            if(!expect(image.valid() && texture.valid() && node.valid() && state.valid(),
                "create complete resource ownership chain"))
            {
                return false;
            }
            imageGuard = image.get();
            textureGuard = texture.get();
            nodeGuard = node.get();
            stateGuard = state.get();
            resources.ClearNoUse();
            expect(imageGuard.valid() && textureGuard.valid() &&
                nodeGuard.valid() && stateGuard.valid(),
                "cleanup must preserve resources held by callers");
            image = nullptr;
            texture = nullptr;
            resources.ClearNoUse();
            expect(imageGuard.valid() && textureGuard.valid() && nodeGuard.valid(),
                "held image node must retain its texture and image through cleanup");
        }
        resources.ClearNoUse();
        expect(!nodeGuard.valid() && !textureGuard.valid() &&
            !imageGuard.valid() && !stateGuard.valid(),
            "one cleanup must release the entire unused resource chain");
    }

    {
        const QString retryPath = root.filePath("retry.png");
        QFile broken(retryPath);
        if(!expect(broken.open(QIODevice::WriteOnly),"create invalid local image"))
        {
            return false;
        }
        broken.write("invalid image");
        broken.close();
        const std::string path = retryPath.toStdString();
        expect(!resources.LoadImage(path,0,0,false).valid(),
            "invalid local image must fail loading");
        expect(!resources.LoadTexture(path,false).valid() &&
            !resources.CreateImageNode(path,0,0,false).valid(),
            "invalid local image must not produce a texture or image node");
        if(!expect(firstPixels.save(retryPath),"replace invalid image with valid pixels"))
        {
            return false;
        }
        auto retried = resources.LoadImage(path,0,0,false);
        expect(retried.valid() && retried->s() == 8 && retried->t() == 6 &&
            resources.LoadTexture(path,false).valid() &&
            resources.CreateImageNode(path,0,0,false).valid(),
            "failed image loads must allow retry through every public image entry");
    }

    {
        const QString modelPath = root.filePath("model.osgt");
        const std::string path = modelPath.toStdString();
        expect(!resources.LoadNode(path,false,false).valid(),
            "missing non-earth model must return no node");
        osg::ref_ptr<osg::Group> model = new osg::Group;
        model->setName("resource-cache-local-model");
        if(!expect(osgDB::writeNodeFile(*model,path),"write real local proxy model"))
        {
            return false;
        }
        auto oldNode = resources.LoadNode(path,false,false);
        auto oldProxy = dynamic_cast<osg::ProxyNode*>(oldNode.get());
        if(!expect(oldProxy != nullptr,"existing non-earth path must create a real proxy"))
        {
            return false;
        }
        expect(resources.LoadNode(path,false,false) == oldNode,
            "non-earth cache hit must reuse its pending proxy");
        auto freshNode = resources.LoadNode(path,false,true);
        auto freshProxy = dynamic_cast<osg::ProxyNode*>(freshNode.get());
        if(!expect(freshProxy != nullptr && freshNode != oldNode,
            "model refresh must replace its pending proxy"))
        {
            return false;
        }
        osg::ref_ptr<osg::Group> staleChild = new osg::Group;
        expect(oldProxy->addChild(staleChild.get()),
            "old asynchronous proxy callback must remain safe after refresh");
        expect(resources.LoadNode(path,false,false) == freshNode,
            "old asynchronous callback must not overwrite the refreshed proxy");
        auto freshChild = osgDB::readRefNodeFile(freshProxy->getFileName(0));
        if(!expect(freshChild.valid() && freshChild->asGroup() &&
            freshChild->getName() == model->getName(),
            "read the named local model through the refreshed proxy filename"))
        {
            return false;
        }
        expect(freshProxy->addChild(freshChild.get()),
            "current proxy must accept its loaded child");
        expect(resources.LoadNode(path,false,false).get() == freshChild.get(),
            "current model callback must publish the loaded child");
        osg::ref_ptr<osg::Group> laterStaleChild = new osg::Group;
        expect(oldProxy->addChild(laterStaleChild.get()),
            "late callback on the old proxy must remain safe");
        expect(resources.LoadNode(path,false,false).get() == freshChild.get(),
            "late old callback must not overwrite the current loaded child");
        resources.ClearNoUse();
        expect(resources.LoadNode(path,false,false).get() == freshChild.get(),
            "cleanup must retain a loaded model held by its caller");

        osg::ref_ptr<osg::Node> orphan;
        {
            std::unique_ptr<CResourceLod> owner(new CResourceLod);
            orphan = owner->LoadNode(path,false,false);
        }
        auto orphanProxy = dynamic_cast<osg::ProxyNode*>(orphan.get());
        if(!expect(orphanProxy != nullptr,"pending proxy must outlive its resource manager"))
        {
            return false;
        }
        osg::observer_ptr<osg::Node> orphanGuard(orphan.get());
        osg::observer_ptr<osg::Group> childGuard;
        {
            osg::ref_ptr<osg::Group> child = new osg::Group;
            childGuard = child.get();
            expect(orphanProxy->addChild(child.get()),
                "proxy callback after loader destruction must safely attach its child");
        }
        expect(childGuard.valid(),"surviving proxy must own its callback child");
        orphan = nullptr;
        expect(!orphanGuard.valid() && !childGuard.valid(),
            "orphan proxy and child must release without retaining the destroyed loader");
    }
    {
        auto font = resources.LoadFont("Data/fonts/courbi.ttf",false);
        if(!expect(font.valid(),"load the real local courbi font"))
        {
            return false;
        }
        resources.ClearNoUse();
        expect(resources.LoadFont("Data/fonts/courbi.ttf",false) == font,
            "cleanup must preserve and reuse a font held by its caller");
        expect(!resources.LoadFont("",false).valid(),"empty font path must be rejected");
    }

    {
        osg::ref_ptr<osg::Image> image;
        const unsigned char expected[4] = {37,89,163,241};
        {
            CResourceLod owner;
            {
                // 像素源先销毁，加载结果必须独立拥有紧密 RGBA8 数据。
                RGBAData data;
                data.unWidth = data.unHeight = 1;
                data.unDataSize = 4;
                data.pRGBAData = new unsigned char[4]{37,89,163,241};
                image = owner.LoadImage(&data);
            }
            if(!expect(image.valid() && image->s() == 1 && image->t() == 1 &&
                image->data() && std::memcmp(image->data(),expected,4) == 0,
                "loaded RGBA image must retain its pixels after the source is destroyed"))
            {
                return false;
            }
            owner.ClearNoUse();
        }
        expect(image->s() == 1 && image->t() == 1 && image->data() &&
            std::memcmp(image->data(),expected,4) == 0,
            "external image reference must retain correct pixels after loader destruction");
        osg::observer_ptr<osg::Image> imageGuard(image.get());
        image = nullptr;
        expect(!imageGuard.valid(),"RGBA image must release after its last external reference");
    }
    return passed;
}

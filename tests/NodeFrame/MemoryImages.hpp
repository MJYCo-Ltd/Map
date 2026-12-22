#ifndef NODEFRAME_MEMORY_IMAGES_HPP
#define NODEFRAME_MEMORY_IMAGES_HPP

#include <QImage>
#include <QTemporaryDir>
#include <osg/Image>
#include <osg/Texture2D>
#include <cstring>
#include <limits>
#include <utility>

// 在 main.cpp 的测试类型定义之后包含，直接复用真实场景和资源实现。
void TestMemoryImages()
{
    RGBAData pixels;
    pixels.unWidth=1;
    pixels.unHeight=2;
    pixels.pRGBAData=new unsigned char[8]{255,0,0,255,0,0,255,255};
    pixels.sInnerName="same-name";
    Check(pixels.ByteSize() == 8,"legacy RGBA length must accept tightly packed pixels");

    RGBAData copied(pixels);
    Check(copied.unDataSize == 8 && copied.pRGBAData != pixels.pRGBAData &&
          copied == pixels,"RGBA copy must own independent bytes and normalize length");
    copied.pRGBAData[0]=17;
    Check(pixels.pRGBAData[0] == 255 && copied != pixels,
          "RGBA equality must compare content without sharing ownership");
    RGBAData assigned;
    Check(&(assigned=copied=pixels) == &assigned && assigned == pixels,
          "RGBA assignment must return its destination for chaining");
    unsigned char* assignedBytes=assigned.pRGBAData;
    assigned=assigned;
    Check(assigned.pRGBAData == assignedBytes && assigned == pixels,
          "RGBA self assignment must preserve its allocation");
    for(unsigned i=0;i != 16;++i)
    {
        assigned=pixels;
    }
    RGBAData moved(std::move(assigned));
    Check(moved == pixels && !assigned.pRGBAData && assigned.ByteSize() == 0,
          "RGBA move construction must transfer and empty ownership");
    assigned=std::move(moved);
    Check(assigned == pixels && !moved.pRGBAData && moved.ByteSize() == 0,
          "RGBA move assignment must release its old allocation and empty the source");
    assigned=std::move(assigned);
    Check(assigned == pixels,"RGBA self move must preserve pixels");
    assigned=RGBAData();
    Check(!assigned.pRGBAData && assigned.ByteSize() == 0,
          "RGBA empty assignment must release the previous buffer");

    RGBAData invalid;
    invalid.unWidth=1;
    invalid.unHeight=2;
    Check(RGBAData(invalid).ByteSize() == 0,"null RGBA must be copied without reading");
    invalid.pRGBAData=new unsigned char[1]{9};
    invalid.unDataSize=1;
    RGBAData rejected(invalid);
    Check(invalid.ByteSize() == 0 && !rejected.pRGBAData,
          "explicit invalid RGBA length must not be read during copying");
    invalid.unWidth=(std::numeric_limits<unsigned short>::max)();
    invalid.unHeight=(std::numeric_limits<unsigned short>::max)();
    invalid.unDataSize=0;
    Check(invalid.ByteSize() == 0 && !RGBAData(invalid).pRGBAData,
          "overflowing RGBA dimensions must be rejected before reading");
    invalid.unWidth=0;
    invalid.unHeight=1;
    Check(invalid.ByteSize() == 0,"zero RGBA dimension must be rejected");

    Scene scene;
    auto& resources=static_cast<CResourceLod&>(scene.resources);
    const unsigned char original[8]={255,0,0,255,0,0,255,255};
    osg::ref_ptr<osg::Image> normal=resources.LoadImage(&pixels);
    pixels.bFlipVertically=true;
    osg::ref_ptr<osg::Image> flipped=resources.LoadImage(&pixels);
    Check(std::memcmp(pixels.pRGBAData,original,8) == 0,
          "resource loading and flipping must not modify caller RGBA");
    if(Check(normal.valid() && flipped.valid(),"real RGBA image loading"))
    {
        Check(normal->getColor(0u,0u,0u).r() > 0.9f &&
              flipped->getColor(0u,0u,0u).b() > 0.9f,
              "RGBA rows must flip only when requested");
        Check(normal.get() != flipped.get(),"opposite row orders must not share cached pixels");
    }
    pixels.bFlipVertically=false;
    osg::ref_ptr<osg::Image> reused=resources.LoadImage(&pixels);
    Check(reused.get() == normal.get(),"identical RGBA content may reuse its resource");
    RGBAData other(pixels);
    other.pRGBAData[0]=0;
    other.pRGBAData[1]=255;
    osg::ref_ptr<osg::Image> different=resources.LoadImage(&other);
    Check(different.valid() && different.get() != normal.get() &&
          different->getColor(0u,0u,0u).g() > 0.9f,
          "same-name different-content RGBA must remain distinct");
    other.sInnerName.clear();
    osg::ref_ptr<osg::Image> anonymous=resources.LoadImage(&other);
    other.pRGBAData[1]=0;
    other.pRGBAData[2]=255;
    osg::ref_ptr<osg::Image> anonymousOther=resources.LoadImage(&other);
    Check(anonymous.valid() && anonymousOther.valid() &&
          anonymous.get() != anonymousOther.get(),
          "anonymous different images must not collide");
    Check(!resources.LoadImage(&invalid).valid(),"invalid RGBA must not enter the resource cache");

    // 直接检查实例的真实纹理，不用测试替身预测资源加载结果。
    const auto imageOf=[](osg::Node* node)->osg::ref_ptr<osg::Image>
    {
        osg::Geometry* geometry=node ? node->asGeometry() : nullptr;
        osg::StateSet* state=geometry ? geometry->getStateSet() : nullptr;
        auto texture=state ? dynamic_cast<osg::Texture2D*>(
            state->getTextureAttribute(0,osg::StateAttribute::TEXTURE)) : nullptr;
        return osg::ref_ptr<osg::Image>(texture ? texture->getImage() : nullptr);
    };

    // 先使用 Data/ 初始化真实渲染状态，再切换图片测试目录。
    ImageNode first(&scene);
    ImageNode second(&scene);
    first.Init();
    second.Init();
    IImage& firstImage=first;
    IImage& secondImage=second;
    firstImage.SetRGBAData(pixels);
    scene.renderer.UpdateRender();
    auto rgbaGeometry=first.GetOsgNode() ? first.GetOsgNode()->asGeometry() : nullptr;
    auto rgbaVertices=rgbaGeometry ?
        dynamic_cast<osg::Vec3Array*>(rgbaGeometry->getVertexArray()) : nullptr;
    Check(rgbaVertices && !rgbaVertices->empty() &&
          rgbaVertices->at(0) == osg::Vec3(-0.5f,-1.f,0),
          "first-frame 1x2 RGBA geometry must retain its exact original dimensions");

    QTemporaryDir directory;
    if(!Check(directory.isValid(),"memory image test directory"))
    {
        return;
    }
    resources.InitPath(directory.path().toStdString()+"/");
    QImage fileImage(2,2,QImage::Format_RGBA8888);
    fileImage.fill(Qt::yellow);
    if(!Check(fileImage.save(directory.filePath("a.bmp"),"BMP"),"write actual file image"))
    {
        return;
    }

    firstImage.SetImagePath("a.bmp");
    Check(firstImage.ImagePath() == "a.bmp","file source must expose its current path");
    scene.renderer.UpdateRender();
    osg::ref_ptr<osg::Image> filePixels=imageOf(first.GetOsgNode());
    Check(filePixels.valid(),"file source must use real resource geometry");
    auto initialGeometry=first.GetOsgNode() ? first.GetOsgNode()->asGeometry() : nullptr;
    auto initialColors=initialGeometry ?
        dynamic_cast<osg::Vec4Array*>(initialGeometry->getColorArray()) : nullptr;
    Check(initialColors && !initialColors->empty() &&
          initialColors->at(0) == osg::Vec4(1,1,1,1),
          "image color snapshot must preserve the original default white");
    firstImage.SetRGBAData(pixels);
    Check(firstImage.ImagePath() == pixels.sInnerName,
          "RGBA source must replace the previous file path with its memory name");
    firstImage.SetImagePath("a.bmp");
    Check(firstImage.ImagePath() == "a.bmp","switching back to a file must restore its path");
    scene.renderer.UpdateRender();
    Check(imageOf(first.GetOsgNode()).get() == filePixels.get(),
          "file to RGBA to same file in one frame must end with the file");

    firstImage.SetImagePath("a.bmp");
    firstImage.SetRGBAData(pixels);
    Check(firstImage.ImagePath() == pixels.sInnerName,"last RGBA source must expose its name");
    pixels.pRGBAData[0]=31;
    scene.renderer.UpdateRender();
    osg::ref_ptr<osg::Image> rgbaPixels=imageOf(first.GetOsgNode());
    Check(rgbaPixels.valid() && rgbaPixels->getColor(0u,0u,0u).r() > 0.9f,
          "RGBA frame must consume bytes copied before the caller modifies them");
    Check(firstImage.ImagePath() == pixels.sInnerName,
          "consuming an RGBA snapshot must retain its public memory name");
    pixels.pRGBAData[0]=255;

    {
        unsigned char external[8]={0,255,0,255,255,0,255,255};
        QImage borrowed(external,1,2,4,QImage::Format_RGBA8888);
        firstImage.SetQImage(borrowed);
        Check(firstImage.ImagePath() == resources.FindQImageKey(borrowed),
              "QImage source must expose its resource key before external bytes change");
        std::memset(external,0,sizeof(external));
    }
    scene.renderer.UpdateRender();
    osg::ref_ptr<osg::Image> qPixels=imageOf(first.GetOsgNode());
    Check(qPixels.valid() && qPixels->getColor(0u,0u,0u).r() > 0.9f &&
          qPixels->getColor(0u,0u,0u).b() > 0.9f,
          "QImage must own its queued bytes and retain its vertical-flip semantics");

    QImage blue(1,1,QImage::Format_RGBA8888);
    blue.fill(Qt::blue);
    firstImage.SetRGBAData(pixels);
    firstImage.SetQImage(blue);
    firstImage.SetImagePath("a.bmp");
    Check(firstImage.ImagePath() == "a.bmp","last file source must expose its path after QImage");
    scene.renderer.UpdateRender();
    Check(imageOf(first.GetOsgNode()).get() == filePixels.get(),
          "RGBA to QImage to file must select the last source");
    firstImage.SetImagePath("a.bmp");
    firstImage.SetQImage(blue);
    firstImage.SetRGBAData(pixels);
    Check(firstImage.ImagePath() == pixels.sInnerName,
          "RGBA must replace the QImage key with its memory name");
    scene.renderer.UpdateRender();
    Check(imageOf(first.GetOsgNode()).get() == rgbaPixels.get(),
          "file to QImage to RGBA must select the last source");
    firstImage.SetImagePath("a.bmp");
    firstImage.SetRGBAData(pixels);
    firstImage.SetQImage(blue);
    Check(firstImage.ImagePath() == resources.FindQImageKey(blue),
          "last QImage source must replace the preceding file and RGBA names");
    scene.renderer.UpdateRender();
    osg::ref_ptr<osg::Node> goodRoot=first.GetOsgNode();
    osg::ref_ptr<osg::Image> goodPixels=imageOf(goodRoot.get());
    Check(goodPixels.valid() && goodPixels->getColor(0u,0u,0u).b() > 0.9f,
          "file to RGBA to QImage must select the last source");

    firstImage.SetImagePath("retry.bmp");
    Check(firstImage.ImagePath() == "retry.bmp","failed file requests must retain their requested path");
    scene.renderer.UpdateRender();
    Check(first.GetOsgNode() == goodRoot.get(),
          "failed file load must retain the previous good image");
    firstImage.SetQImage(QImage());
    scene.renderer.UpdateRender();
    Check(first.GetOsgNode() == goodRoot.get(),"null QImage must retain the previous good image");
    firstImage.SetRGBAData(invalid);
    Check(firstImage.ImagePath().empty(),"anonymous invalid RGBA must clear the previous source name");
    scene.renderer.UpdateRender();
    Check(first.GetOsgNode() == goodRoot.get(),"invalid RGBA must retain the previous good image");
    if(Check(fileImage.save(directory.filePath("retry.bmp"),"BMP"),"write file for same-path retry"))
    {
        firstImage.SetImagePath("retry.bmp");
        scene.renderer.UpdateRender();
        Check(imageOf(first.GetOsgNode()).valid() &&
              imageOf(first.GetOsgNode()).get() != goodPixels.get(),
              "a failed path must be retryable without changing its name");
    }

    RGBAData unnamed(pixels);
    unnamed.sInnerName.clear();
    firstImage.SetRGBAData(unnamed);
    Check(firstImage.ImagePath().empty(),"anonymous valid RGBA must clear the previous file path");
    firstImage.SetRGBAData(pixels);
    secondImage.SetRGBAData(pixels);
    Check(firstImage.ImagePath() == pixels.sInnerName &&
          secondImage.ImagePath() == pixels.sInnerName,
          "named RGBA sources must expose their memory names independently");
    scene.renderer.UpdateRender();
    osg::ref_ptr<osg::Node> secondRoot=second.GetOsgNode();
    osg::ref_ptr<osg::Node> shared=resources.CreateImageNode(&pixels);
    osg::Geometry* sharedGeometry=shared.valid() ? shared->asGeometry() : nullptr;
    if(!Check(sharedGeometry && first.GetOsgNode() && secondRoot.valid(),
              "shared resource and both image instances"))
    {
        return;
    }
    auto sharedVertices=dynamic_cast<osg::Vec3Array*>(sharedGeometry->getVertexArray());
    auto sharedColors=dynamic_cast<osg::Vec4Array*>(sharedGeometry->getColorArray());
    if(!Check(sharedVertices && !sharedVertices->empty() &&
              sharedColors && !sharedColors->empty(),"real image source arrays"))
    {
        return;
    }
    const osg::Vec3 originalVertex=sharedVertices->at(0);
    const osg::Vec4 originalColor=sharedColors->at(0);
    first.SetColor(SceneColor(0.25f,0.5f,0.75f,0.5f));
    SceneImageSize size;
    size.unWidth=11;
    size.unHeight=7;
    firstImage.SetImageSize(size);
    first.SetCanPick(true);
    first.SetVisible(false);
    scene.renderer.UpdateRender();
    auto firstGeometry=first.GetOsgNode()->asGeometry();
    auto firstVertices=dynamic_cast<osg::Vec3Array*>(firstGeometry->getVertexArray());
    auto firstColors=dynamic_cast<osg::Vec4Array*>(firstGeometry->getColorArray());
    Check(firstVertices && firstVertices->at(0) == osg::Vec3(-5.5f,-3.5f,0) &&
          firstColors && firstColors->at(0) == osg::Vec4(0.25f,0.5f,0.75f,0.5f),
          "instance style must apply exact dimensions and color");
    Check(sharedVertices->at(0) == originalVertex && sharedColors->at(0) == originalColor &&
          second.GetOsgNode() == secondRoot.get(),
          "style updates must not mutate the resource or another instance");
    Check(first.GetOsgNode()->getNodeMask() == 0 && first.PickID() != 0 &&
          second.PickID() == 0 && second.GetOsgNode()->getNodeMask() != 0,
          "shared pixels must preserve independent visibility and pick state");
    Check(imageOf(first.GetOsgNode()).get() == imageOf(second.GetOsgNode()).get(),
          "independent styles must retain the shared original image");
    const auto& idName=osgEarth::Registry::instance()->getObjectIndex()->getObjectIDUniformName();
    Check(!sharedGeometry->getOrCreateStateSet()->getUniform(idName),
          "instance picking must not tag the shared image resource");
    osg::ref_ptr<osg::Node> styled=first.GetOsgNode();
    scene.renderer.SubMessage(&first);
    scene.renderer.UpdateRender();
    Check(first.GetOsgNode() == styled.get(),"clean image frame must not rebuild its styled instance");
    firstImage.SetImageSize(SceneImageSize());
    scene.renderer.UpdateRender();
    firstVertices=dynamic_cast<osg::Vec3Array*>(first.GetOsgNode()->asGeometry()->getVertexArray());
    Check(firstVertices && firstVertices->at(0) == originalVertex,
          "clearing explicit dimensions must restore the original resource geometry");
}

#endif

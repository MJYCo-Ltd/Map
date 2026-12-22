#include <Inner/OsgExtern/OsgExtern.h>
#include <osgEarth/ScreenSpaceLayout>
#include "SceneLabel.h"

CSceneLabel::~CSceneLabel()
{
    CSceneLabel::PrepareForRemoval();
}

void CSceneLabel::PrepareForRemoval()
{
    BeginRemoval();
    ISceneNode* pAttachNode;
    {
        std::lock_guard<std::mutex> lock(m_propertyMutex);
        pAttachNode = m_pAttachNode;
    }
    if(pAttachNode != nullptr)
    {
        DisAttachNode(pAttachNode);
    }
    ImplCommonSceneNode<ILabel>::PrepareForRemoval();
}

void CSceneLabel::AttachNodeRemoved(IOsgSceneNode* pHost)
{
    ISceneNode* pAttachNode;
    {
        std::lock_guard<std::mutex> lock(m_propertyMutex);
        if(m_pAttachHost != pHost)
        {
            return;
        }
        pAttachNode = m_pAttachNode;
    }
    if(pAttachNode != nullptr)
    {
        DisAttachNode(pAttachNode);
    }
}

/// 设置绑定的节点
bool CSceneLabel::SetAttachNode(ISceneNode *pSceneNode)
{
    if(GetLifetime().expired())
    {
        return false;
    }
    if(pSceneNode != this && nullptr !=pSceneNode &&
            m_pSceneGraph == pSceneNode->GetBoundSceneGraph())
    {
        ISceneNode* pAttachNode;
        {
            std::lock_guard<std::mutex> lock(m_propertyMutex);
            pAttachNode = m_pAttachNode;
            if(pAttachNode == pSceneNode && !m_attachLifetime.expired())
            {
                return true;
            }
        }
        auto pHost = pSceneNode->AsOsgSceneNode();
        if(pHost == nullptr || pHost->GetRealNode() == nullptr || GetRealNode() == nullptr)
        {
            return false;
        }
        const auto lifetime = pHost->GetLifetime();
        if(lifetime.expired() || !pHost->BindAttach(this))
        {
            return false;
        }
        auto observers = pHost->AttachObservers();
        osg::ref_ptr<osg::Node> attachOsgNode = pHost->GetRealNode();
        if(nullptr != pAttachNode)
        {
            DisAttachNode(pAttachNode);
        }

        auto bound = attachOsgNode->getBound();
        osg::Vec3 pos = bound._center;
        pos.x() += bound._radius;
        {
            std::lock_guard<std::mutex> lock(m_propertyMutex);
            m_pAttachNode = pSceneNode;
            m_pAttachHost = pHost;
            m_attachLifetime = lifetime;
            m_attachObservers = std::move(observers);
            m_attachOsgNode = attachOsgNode.get();
            m_stPos.dX = pos.x();
            m_stPos.dY = pos.y();
            m_stPos.dZ = pos.z();
            m_bPosChanged = true;
        }
        ImplSceneNode<ILabel>::NodeChanged();

        // 登记完成后同步宿主最新请求值，包括绑定前已经隐藏的宿主。
        NodeVisibleChanged(pSceneNode->IsVisible());

        m_pSceneGraph->SceneGraphRender()->AddUpdateOperation(
                    new COSGAttachNode(
                        attachOsgNode.get()
                        ,GetRealNode()
                        ,true));
        return(true);
    }

    return(false);
}

/// 取消绑定
bool CSceneLabel::DisAttachNode(ISceneNode *pSceneNode)
{
    if(nullptr != pSceneNode)
    {
        std::shared_ptr<ObserverList<ISceneNodeAttach>> observers;
        osg::ref_ptr<osg::Node> attachOsgNode;
        {
            std::lock_guard<std::mutex> lock(m_propertyMutex);
            if(m_pAttachNode != pSceneNode)
            {
                return false;
            }
            m_pAttachNode = nullptr;
            m_pAttachHost = nullptr;
            m_attachLifetime.reset();
            observers = std::move(m_attachObservers);
            m_attachOsgNode.lock(attachOsgNode);
            m_attachOsgNode = nullptr;
        }
        // 登记独立于宿主寿命，退役或地址复用后也无需解引用旧宿主。
        if(observers)
        {
            observers->Remove(this);
        }

        if(attachOsgNode.valid() && GetRealNode() != nullptr)
        {
            m_pSceneGraph->SceneGraphRender()->AddUpdateOperation(
                        new COSGAttachNode(attachOsgNode.get(),GetRealNode(),false));
        }
        return(true);
    }

    return(false);
}

void CSceneLabel::NodeVisibleChanged(bool bVisible)
{
    ISceneNode* host;
    {
        std::lock_guard<std::mutex> lock(m_propertyMutex);
        host = m_pAttachNode;
    }
    // 通知正在执行时由宿主 ObserverList 保护；解绑会等回调退出。
    if(host) bVisible = host->IsVisible();
    ImplSceneNode<ILabel>::SetVisible(bVisible);
}

void CSceneLabel::AddIntoParent(osg::Group *pParent)
{
    ImplSceneNode<ILabel>::AddNode(pParent,GetRealNode());
}

void CSceneLabel::DelFromParent(osg::Group *pParent)
{
    ImplSceneNode<ILabel>::DelNode(pParent,GetRealNode());
}

/// 初始化节点
void CSceneLabel::InitNode()
{
    {
        std::lock_guard<std::mutex> lock(m_propertyMutex);
        m_bOpenCull=false;
        /// 设置初始颜色
        m_stOutColor.fR=m_stOutColor.fG=m_stOutColor.fB=0.f;
        m_stBoundingBoxColor.fR=m_stBoundingBoxColor.fB=0.f;
        m_frame.fFontSize=m_fFontSize;
        m_frame.stBoundingBoxColor=m_stBoundingBoxColor;
    }
    ImplCommonSceneNode<ILabel>::InitNode();

    m_pText = new osgEarth::Text;
    m_pText->setDataVariance(osg::Object::DYNAMIC);

    /// 设置字体大小
    m_pText->setCharacterSize(m_frame.fFontSize);
    m_pText->setAlignment(osgText::Text::LEFT_CENTER);
    m_pText->setAxisAlignment(osgText::Text::SCREEN);
    m_pText->setCharacterSizeMode(osgText::Text::SCREEN_COORDS);
    m_pText->setDrawMode(osgText::Text::TEXT);
    m_pText->setBoundingBoxColor(osg::Vec4(m_frame.stBoundingBoxColor.fR,m_frame.stBoundingBoxColor.fG
                                           ,m_frame.stBoundingBoxColor.fB,m_frame.stBoundingBoxColor.fA));
    m_pText->setBackdropType(osgText::Text::OUTLINE);
    ImplSceneNode<ILabel>::SetOsgNode(m_pText.get());
}

void CSceneLabel::CaptureFrameProperties()
{
    ImplCommonSceneNode<ILabel>::CaptureFrameProperties();
    m_frame.bInfoChanged=std::exchange(m_bInfoChanged,false);
    m_frame.bBoundingBoxVisibleChanged=std::exchange(m_bBoundingBoxVisibleChanged,false);
    m_frame.bFontSizeChanged=std::exchange(m_bFontSizeChanged,false);
    m_frame.bFillColorChanged=std::exchange(m_bFillColorChanged,false);
    m_frame.bOutColorChanged=std::exchange(m_bOutColorChanged,false);
    m_frame.bBoundingBoxColorChanged=std::exchange(m_bBoudingBoxColorChanged,false);
    m_frame.bPosChanged=std::exchange(m_bPosChanged,false);
    m_frame.bFontChanged=std::exchange(m_bFontChanged,false);
    m_frame.bPixelOffChanged=std::exchange(m_bPixelOffChanged,false);
    if(m_frame.bInfoChanged)
    {
        m_frame.sInfo=m_sInfo;
    }
    if(m_frame.bFontChanged)
    {
        m_frame.sFont=m_sFont;
    }
    m_frame.bShowBoundingBox=m_bShowBoundingBox;
    m_frame.fFontSize=m_fFontSize;
    m_frame.stPos=m_stPos;
    m_frame.stFillColor=m_stFillColor;
    m_frame.stOutColor=m_stOutColor;
    m_frame.stBoundingBoxColor=m_stBoundingBoxColor;
    m_frame.stPixelOffset=m_stPixelOffset;
}

/// 更新节点
void CSceneLabel::UpdateNodeFrame()
{
    if(m_frame.bFontChanged)
    {
        auto pFont = m_pSceneGraph->ResouceLoader()->LoadFont(m_frame.sFont);
        if(nullptr != pFont)
        {
            m_pText->setFont(pFont);
        }
    }

    if(m_frame.bInfoChanged)
    {
        m_pText->setText(m_frame.sInfo,osgText::String::ENCODING_UTF8);
    }

    if(m_frame.bFontSizeChanged)
    {
        m_pText->setCharacterSize(m_frame.fFontSize);
    }

    if(m_frame.bFillColorChanged)
    {
        m_pText->setColor(osg::Vec4(m_frame.stFillColor.fR,m_frame.stFillColor.fG
                                    ,m_frame.stFillColor.fB,m_frame.stFillColor.fA));
    }

    if(m_frame.bOutColorChanged)
    {
        m_pText->setBackdropColor(osg::Vec4(m_frame.stOutColor.fR,m_frame.stOutColor.fG
                                    ,m_frame.stOutColor.fB,m_frame.stOutColor.fA));
    }

    if(m_frame.bPosChanged)
    {
        m_pText->setPosition(osg::Vec3(m_frame.stPos.dX,m_frame.stPos.dY,m_frame.stPos.dZ));
    }

    if(m_frame.bBoundingBoxVisibleChanged)
    {
        if(m_frame.bShowBoundingBox)
        {
            m_pText->setDrawMode(osgText::Text::TEXT|osgText::Text::BOUNDINGBOX
                                 |osgText::Text::FILLEDBOUNDINGBOX);
        }
        else
        {
            m_pText->setDrawMode(osgText::Text::TEXT);
        }
    }

    if(m_frame.bBoundingBoxColorChanged)
    {
        m_pText->setBoundingBoxColor(osg::Vec4(m_frame.stBoundingBoxColor.fR,m_frame.stBoundingBoxColor.fG
                                               ,m_frame.stBoundingBoxColor.fB,m_frame.stBoundingBoxColor.fA));
    }

    if(m_frame.bPixelOffChanged)
    {
        auto pLayoutData=osgEarth::ScreenSpaceLayoutData::getOrCreate(m_pText.get());
        pLayoutData->setPixelOffset(osg::Vec2s(m_frame.stPixelOffset.sWidth,m_frame.stPixelOffset.sHeight));
    }

}

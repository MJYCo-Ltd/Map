#ifndef CSCENELABEL_H
#define CSCENELABEL_H
#include <osgEarth/Text>

#include <Plot/SceneShape/ILabel.h>
#include <Inner/ImplCommonSceneNode.hpp>

class CSceneLabel:public ImplCommonSceneNode<ILabel>,public ISceneNodeAttach
{
public:
    CONSTRUCTOR(CSceneLabel,ImplCommonSceneNode<ILabel>)

    ~CSceneLabel() override;
    void PrepareForRemoval() override;
    void AttachNodeRemoved(IOsgSceneNode* pHost) override;

    /**
     * @brief 设置依附节点
     */
    bool SetAttachNode(ISceneNode* pSceneNode);
    bool DisAttachNode(ISceneNode* pSceneNode);

    void NodeVisibleChanged(bool);
    void AddIntoParent(osg::Group*);
    void DelFromParent(osg::Group*);

protected:
    void InitNode();
    void CaptureFrameProperties() override;
    void UpdateNodeFrame() override;

    void FontChanged()SET_TRUE_NODE_UPDATE(m_bFontChanged)
    void InfoChanged()SET_TRUE_NODE_UPDATE(m_bInfoChanged)
    void PosChanged()SET_TRUE_NODE_UPDATE(m_bPosChanged)
    void BoundingBoxVisibleChanged()SET_TRUE_NODE_UPDATE(m_bBoundingBoxVisibleChanged)
    void FontSizeChanged()SET_TRUE_NODE_UPDATE(m_bFontSizeChanged)
    void FillColorChanged()SET_TRUE_NODE_UPDATE(m_bFillColorChanged)
    void OutColorChanged()SET_TRUE_NODE_UPDATE(m_bOutColorChanged)
    void BoundingBoxColorChanged()SET_TRUE_NODE_UPDATE(m_bBoudingBoxColorChanged)
    void PixelOffChanged()SET_TRUE_NODE_UPDATE(m_bPixelOffChanged)
protected:
    IOsgSceneNode* m_pAttachHost{};
    std::shared_ptr<ObserverList<ISceneNodeAttach>> m_attachObservers;
    osg::observer_ptr<osg::Node> m_attachOsgNode;
    bool m_bInfoChanged{false};
    bool m_bBoundingBoxVisibleChanged{false};
    bool m_bFontSizeChanged{false};
    bool m_bFillColorChanged{false};
    bool m_bOutColorChanged{false};
    bool m_bBoudingBoxColorChanged{false};
    bool m_bPosChanged{false};
    bool m_bFontChanged{false};
    bool m_bPixelOffChanged{false};
    struct FrameProperties
    {
        bool bInfoChanged{false};
        bool bBoundingBoxVisibleChanged{false};
        bool bFontSizeChanged{false};
        bool bFillColorChanged{false};
        bool bOutColorChanged{false};
        bool bBoundingBoxColorChanged{false};
        bool bPosChanged{false};
        bool bFontChanged{false};
        bool bPixelOffChanged{false};
        bool bShowBoundingBox{false};
        float fFontSize{20.f};
        std::string sInfo;
        std::string sFont;
        ScenePos stPos;
        SceneColor stFillColor;
        SceneColor stOutColor;
        SceneColor stBoundingBoxColor;
        ScenePixelOffset stPixelOffset;
    };
    FrameProperties m_frame;
    osg::observer_ptr<osgEarth::Text> m_pText;
};

#endif // CSCENELABEL_H

#ifndef INTERFACE_SCENE_LABEL_HEARDER_H
#define INTERFACE_SCENE_LABEL_HEARDER_H
#include <string>
#include <memory>
#include <Plot/SceneShape/ICommonSceneNode.h>

/**
 * @brief 绘制模型的形状节点
 */
class ILabel:public ICommonSceneNode
{
public:
    CONSTRUCTOR(ILabel,ICommonSceneNode)

    /**
     * @brief 设置显示内容
     * @attention 编码方式为utf-8编码
     */
    void SetText(const std::string& sInfo){std::lock_guard<std::mutex> lock(m_propertyMutex);JUDGE_EQUAL_CALL_FUNCTION(sInfo,m_sInfo,InfoChanged)}
    std::string Text()const {std::lock_guard<std::mutex> lock(m_propertyMutex);return(m_sInfo);}

    /**
     * @brief 设置显示内容
     * @attention 编码方式为utf-8编码
     */
    void SetFont(const std::string& sFont){std::lock_guard<std::mutex> lock(m_propertyMutex);JUDGE_EQUAL_CALL_FUNCTION(sFont,m_sFont,FontChanged)}
    std::string Font()const{std::lock_guard<std::mutex> lock(m_propertyMutex);return(m_sFont);}

    /**
     * @brief 设置点的位置
     */
    void SetPos(const ScenePos& rPos){std::lock_guard<std::mutex> lock(m_propertyMutex);JUDGE_EQUAL_CALL_FUNCTION(rPos,m_stPos,PosChanged)}
    ScenePos Pos()const{std::lock_guard<std::mutex> lock(m_propertyMutex);return(m_stPos);}

    /**
     * @brief 设置字体边框
     */
    void SetShowBoundingBox(bool bShow){std::lock_guard<std::mutex> lock(m_propertyMutex);JUDGE_EQUAL_CALL_FUNCTION(bShow,m_bShowBoundingBox,BoundingBoxVisibleChanged)}
    bool ShowBoundingBox(){std::lock_guard<std::mutex> lock(m_propertyMutex);return(m_bShowBoundingBox);}

    /**
     * @brief 字体大小修改
     */
    void SetFontSize(float fFontSize){std::lock_guard<std::mutex> lock(m_propertyMutex);JUDGE_FLOAT_CALL_FUNCTION(fFontSize,m_fFontSize,FontSizeChanged)}
    float FontSize()const{std::lock_guard<std::mutex> lock(m_propertyMutex);return(m_fFontSize);}

    /**
     * @brief 设置字体颜色
     */
    void SetFontFillColor(const SceneColor& rColor){std::lock_guard<std::mutex> lock(m_propertyMutex);JUDGE_EQUAL_CALL_FUNCTION(rColor,m_stFillColor,FillColorChanged)}
    SceneColor FontFillColor() const{std::lock_guard<std::mutex> lock(m_propertyMutex);return(m_stFillColor);}

    /**
     * @brief 设置字体边框颜色
     */
    void SetFontOutColor(const SceneColor& rColor){std::lock_guard<std::mutex> lock(m_propertyMutex);JUDGE_EQUAL_CALL_FUNCTION(rColor,m_stOutColor,OutColorChanged)}
    SceneColor FontOutColor() const{std::lock_guard<std::mutex> lock(m_propertyMutex);return(m_stOutColor);}

    /**
     * @brief 设置背景盒子颜色
     */
    void SetBoundingBoxColor(const SceneColor& rColor){std::lock_guard<std::mutex> lock(m_propertyMutex);JUDGE_EQUAL_CALL_FUNCTION(rColor,m_stBoundingBoxColor,BoundingBoxColorChanged)}
    SceneColor BoundingBoxColor()const{std::lock_guard<std::mutex> lock(m_propertyMutex);return (m_stBoundingBoxColor);}

    /**
     * @brief 设置屏幕位置偏移
     * @attention 设置屏幕固定偏移
     * @attention SetPixelOffset与SetAttachNode最好设置一个
     */
    void SetPixelOffset(const ScenePixelOffset& rPixelOffset){std::lock_guard<std::mutex> lock(m_propertyMutex);JUDGE_EQUAL_CALL_FUNCTION(rPixelOffset,m_stPixelOffset,PixelOffChanged)}
    ScenePixelOffset PixelOffset()const{std::lock_guard<std::mutex> lock(m_propertyMutex);return(m_stPixelOffset);}

    /**
     * @brief 设置依附的节点
     * @attention 会根据绑定节点的包围盒计算真实位置的偏移量
     */
    virtual bool SetAttachNode(ISceneNode* pSceneNode)=0;
    virtual bool DisAttachNode(ISceneNode* pSceneNode)=0;
    ISceneNode* AttachNode()const{std::lock_guard<std::mutex> lock(m_propertyMutex);return m_attachLifetime.expired() ? nullptr : m_pAttachNode;}
protected:
    virtual ~ILabel(){}
    virtual void FontChanged()=0;
    virtual void InfoChanged()=0;
    virtual void PosChanged()=0;
    virtual void BoundingBoxVisibleChanged()=0;
    virtual void FontSizeChanged()=0;
    virtual void FillColorChanged()=0;
    virtual void OutColorChanged()=0;
    virtual void BoundingBoxColorChanged()=0;
    virtual void PixelOffChanged()=0;

protected:
    ISceneNode* m_pAttachNode{};
    std::weak_ptr<void> m_attachLifetime;
    bool       m_bShowBoundingBox{false};
    float      m_fFontSize{20.f};
    std::string m_sInfo;
    std::string m_sFont;
    ScenePos   m_stPos;
    SceneColor m_stFillColor;
    SceneColor m_stOutColor;
    SceneColor m_stBoundingBoxColor;
    ScenePixelOffset m_stPixelOffset;
};

#endif//INTERFACE_LABEL_HEARDER_H

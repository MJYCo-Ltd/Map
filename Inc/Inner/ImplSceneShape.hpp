#ifndef IMPL_SCENE_SHAPE_H
#define IMPL_SCENE_SHAPE_H
#include <osg/Geometry>
#include <Inner/ImplCommonSceneNode.hpp>

/**
 *  实现ISceneNode所有的接口
 */
template <typename T>
class ImplSceneShape:public ImplCommonSceneNode<T>
{
public:
    CONSTRUCTOR(ImplSceneShape,ImplCommonSceneNode<T>)

    /**
     * @brief 初始化节点
     */
    void InitNode()
    {
        {
            std::lock_guard<std::mutex> lock(this->m_propertyMutex);
            m_frameProperties = T::m_drawProperties;
            m_frameColor = T::m_stColor;
        }
        ImplCommonSceneNode<T>::m_unStateSet |= POLYGON_OFFSET_STATE;

        ImplCommonSceneNode<T>::InitNode();
        /// 创建显示体
        m_pGeometry = new osg::Geometry;
        m_pGeometry->setDataVariance(osg::Object::DYNAMIC);
        m_pGeometry->setNodeMask(~PICK_MASK);

        ImplCommonSceneNode<T>::SetOsgNode(m_pGeometry.get());

        /// 创建颜色
        m_pColorArray = new osg::Vec4Array;
        m_pColorArray->push_back(osg::Vec4(m_frameColor.fR,m_frameColor.fG,m_frameColor.fB,m_frameColor.fA));
        m_pGeometry->setColorArray(m_pColorArray,osg::Array::BIND_OVERALL);

        ///创建顶点
        m_pVertexArray = new osg::Vec3Array;
        m_pGeometry->setVertexArray(m_pVertexArray);

        ///创建法线
        m_pNormals = new osg::Vec3Array(osg::Array::BIND_PER_VERTEX);
        m_pGeometry->setNormalArray(m_pNormals);

        /// 构建绘制的形状
        CreateShape();
    }

protected:
    void CaptureFrameProperties() override
    {
        ImplCommonSceneNode<T>::CaptureFrameProperties();
        m_frameColorChanged = std::exchange(m_bColorChanged,false);
        m_frameShapeChanged = std::exchange(m_bShapeChanged,false);
        if(m_frameColorChanged)
        {
            m_frameColor = T::m_stColor;
        }
        if(m_frameShapeChanged)
        {
            m_frameProperties = T::m_drawProperties;
        }
    }

    virtual void CreateShape()=0;
    virtual void UpdateShape()=0;
    virtual void UpdateSensorFrame(){}

    /// 形状更改
    void ShapeChanged()SET_TRUE_NODE_UPDATE(m_bShapeChanged)
    void ColorChanged()SET_TRUE_NODE_UPDATE(m_bColorChanged)

    /// 颜色修改
    virtual void UpdateColor()
    {
        ImplCommonSceneNode<T>::SetFrameState(
            BLEND_STATE,!JUDGE_FLOAT_EQUAL(m_frameColor.fA,1.f));
        m_pColorArray->at(0).set(m_frameColor.fR,m_frameColor.fG,m_frameColor.fB,m_frameColor.fA);
    }

    /// 帧调用
    void UpdateNodeFrame() override final
    {
        UpdateSensorFrame();

        if(m_frameColorChanged)
        {
            UpdateColor();
            m_pColorArray->dirty();
        }

        if(m_frameShapeChanged)
        {
            UpdateShape();
            m_pVertexArray->dirty();
            m_pGeometry->dirtyBound();
        }
    }
protected:
    osg::observer_ptr<osg::Geometry> m_pGeometry;
    osg::ref_ptr<osg::Vec3Array>     m_pVertexArray;
    osg::ref_ptr<osg::Vec4Array>     m_pColorArray;
    osg::ref_ptr<osg::Vec3Array>     m_pNormals;
    bool       m_bColorChanged{false};
    bool       m_bShapeChanged{false};
    bool       m_frameColorChanged{false};
    bool       m_frameShapeChanged{false};
    SceneColor m_frameColor;
    typename T::DrawProperties m_frameProperties;
};

#endif // IMPL_SCENE_SHAPE_H

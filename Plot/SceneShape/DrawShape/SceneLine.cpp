#include <osg/Depth>
#include "SceneLine.h"

void CSceneLine::CreateShape()
{
    m_pPreviousPoints = new osg::Vec3Array;
    m_pPreviousPoints->setBinding(osg::Array::BIND_PER_VERTEX);
    m_pGeometry->setVertexAttribArray(osg::Drawable::ATTRIBUTE_6, m_pPreviousPoints);

    m_pNextPoints = new osg::Vec3Array;
    m_pNextPoints->setBinding(osg::Array::BIND_PER_VERTEX);
    m_pGeometry->setVertexAttribArray(osg::Drawable::ATTRIBUTE_7, m_pNextPoints);

    m_pDrawArrays=new osg::DrawArrays(GL_LINE_STRIP,0,m_pVertexArray->size());
    m_pGeometry->addPrimitiveSet(m_pDrawArrays);
	MergeStateSet(LINE_DRAW_STATE | BLEND_STATE);
}

void CSceneLine::UpdateShape()
{
    if(m_frameCountChanged || m_frameLineChanges.width)
    {
        ImplSceneGeometry<ILine>::UpdateShape();

        /// 更新上一个顶点和下一个顶点的值
        int nSize = m_pVertexArray->size();
        // 1px 同样走屏幕空间扩展；邻接属性必须与每一帧的顶点数一致。
        {
            m_pPreviousPoints->resize(nSize);
            m_pNextPoints->resize(nSize);

            int previous=0;
            for(int i=0;i<nSize;++i)
            {
                if(i > 0 && m_pVertexArray->at(i) != m_pVertexArray->at(i-1))
                    previous=i-1;
                m_pPreviousPoints->at(i)=m_pVertexArray->at(previous);
            }
            int next=nSize-1;
            for(int i=nSize-1;i>=0;--i)
            {
                if(i+1 < nSize && m_pVertexArray->at(i) != m_pVertexArray->at(i+1))
                    next=i+1;
                m_pNextPoints->at(i)=m_pVertexArray->at(next);
            }

            m_pPreviousPoints->dirty();
            m_pNextPoints->dirty();
        }
    }

    /// 如果宽度修改
    if(m_frameLineChanges.width)
    {
        m_pGeometry->getOrCreateStateSet()->getOrCreateUniform("LineWidth",osg::Uniform::FLOAT)->set(static_cast<float>(m_frameProperties.m_nLineWidth));
    }

    /// 是否开启发光
    if(m_frameLineChanges.glow)
    {
        if(m_frameProperties.m_bOpenGlow)
        {
             
            m_pGeometry->getOrCreateStateSet()->setDefine("LINE_GLOW");
        }
        else
        {
            m_pGeometry->getOrCreateStateSet()->removeDefine("LINE_GLOW");
        }
    }

    /// 如果线性修改
    if(m_frameLineChanges.type)
    {
        switch(m_frameProperties.m_emLineType)
        {
        case SOLID_LINE:
            m_pGeometry->getOrCreateStateSet()->getOrCreateUniform("LineStipplePattern",osg::Uniform::INT)->set(0xFFFF);
            break;
        case DOTTED_LINE:
            m_pGeometry->getOrCreateStateSet()->getOrCreateUniform("LineStipplePattern",osg::Uniform::INT)->set(0xFF00);
            break;
        }
    }
}

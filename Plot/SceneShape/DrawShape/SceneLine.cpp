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
        if(nSize > 1 && m_frameProperties.m_nLineWidth > 1)
        {
            m_pPreviousPoints->resize(nSize);
            m_pNextPoints->resize(nSize);

            for(int i=0;i<nSize;++i)
            {
                if(0 == i)
                {
                    m_pPreviousPoints->at(0).set(m_pVertexArray->at(0));
                    m_pNextPoints->at(0).set(m_pVertexArray->at(0));
                }
                else if((nSize-1)==i)
                {
                    m_pPreviousPoints->at(i).set(m_pVertexArray->at(i-1));
                    m_pNextPoints->at(i-1).set(m_pVertexArray->at(i));
                    m_pNextPoints->at(i).set(m_pVertexArray->at(i));
                }
                else
                {
                    m_pPreviousPoints->at(i).set(m_pVertexArray->at(i-1));
                    m_pNextPoints->at(i-1).set(m_pVertexArray->at(i));
                }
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

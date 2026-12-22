#ifndef IMPL_SCENE_LOD_GROUP_H
#define IMPL_SCENE_LOD_GROUP_H

#include <osg/LOD>
#include <vector>
#include <SceneGraph/ISceneGroup.h>
#include <Inner/Common/ImplSceneGroup.hpp>


/**
 *  实现ISceneLodGroup所有的接口
 */
template <typename T>
class ImplSceneLodGroup:public ImplSceneGroup<T>
{
public:
    CONSTRUCTOR(ImplSceneLodGroup,ImplSceneGroup<T>)
	
protected:
    void InitNode()
    {
        ImplCommonSceneNode<T>::InitNode();
        m_pLod = new osg::LOD;
        ImplSceneGroup<T>::SetGroupNode(m_pLod.get());
    }

    void ChangeTypeChanged()SET_TRUE_NODE_UPDATE(m_bTypeChanged)
    void LevelsChanged()SET_TRUE_NODE_UPDATE(m_bLevelsChanged)

    void CaptureFrameProperties() override
    {
        ImplSceneGroup<T>::CaptureFrameProperties();
        m_bFrameTypeChanged=std::exchange(m_bTypeChanged,false);
        if(m_bFrameTypeChanged)
        {
            m_frameType=T::m_emType;
        }
        if(m_bLevelsChanged)
        {
            m_frameLevels=T::m_vLevelInfos;
            m_bLevelsChanged=false;
            m_bFrameLevelsChanged=true;
        }
    }

    void UpdateNodeFrame() override
    {
        if(m_bFrameTypeChanged)
        {
            switch (m_frameType)
            {
            case T::NODE_EYE_DISTANCE:
                m_pLod->setRangeMode(osg::LOD::DISTANCE_FROM_EYE_POINT);
                break;
            case T::NODE_SCREEN_PIXEL:
                m_pLod->setRangeMode(osg::LOD::PIXEL_SIZE_ON_SCREEN);
                break;
            }
        }

        if(m_bFrameLevelsChanged)
        {
            if(m_pLod->getNumChildren()-1 == m_frameLevels.size())
            {
                if(m_frameLevels.empty())
                {
                    m_pLod->setRange(0,0,FLT_MAX);
                }
                else
                {
                    int i=0;
                    m_pLod->setRange(i,m_frameLevels[i],FLT_MAX);

                    for(i=1; i<m_frameLevels.size();++i)
                    {
                        m_pLod->setRange(i,m_frameLevels[i],m_frameLevels[i-1]);
                    }

                    m_pLod->setRange(i,0,m_frameLevels[i-1]);
                }

                m_bFrameLevelsChanged = false;
                RenderCall::m_bCallOne = true;
            }
            else
            {
                RenderCall::m_bCallOne = false;
            }
        }
    }

protected:
    osg::observer_ptr<osg::LOD> m_pLod;
    bool  m_bTypeChanged{false};
    bool  m_bLevelsChanged{false};
    bool  m_bFrameTypeChanged{false};
    // 子节点尚未挂接时保留本帧快照，后续帧继续重试。
    bool  m_bFrameLevelsChanged{false};
    typename T::SCENE_NODE_CHANGE_TYPE m_frameType{T::NODE_EYE_DISTANCE};
    std::vector<float> m_frameLevels;
};

#endif // QT_OSG_SCENE_NODE_H

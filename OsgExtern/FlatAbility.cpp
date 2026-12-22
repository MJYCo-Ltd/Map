#include "FlatAbility.h"
#include <Inner/ILoadResource.h>

void CFlatAbility::InitAbility()
{
    {
        std::lock_guard<std::mutex> lock(m_abilityMutex);
        if(m_enabled)
        {
            return;
        }
        m_enabled = true;
    }
    AbilityStatusChanged();
}

void CFlatAbility::RemoveAbility()
{
    {
        std::lock_guard<std::mutex> lock(m_abilityMutex);
        if(!m_enabled)
        {
            return;
        }
        m_enabled = false;
    }
    AbilityStatusChanged();
}

void CFlatAbility::UpdateAbility()
{
    ImplNodeAbility<IFlatAbility>::UpdateAbility();
}

unsigned CFlatAbility::StateBits() const
{
    std::lock_guard<std::mutex> lock(m_abilityMutex);
    return m_enabled ? unsigned(FLAT_STATE) : 0u;
}

std::shared_ptr<const INodeAbility::FrameState> CFlatAbility::CaptureFrame()
{
    std::lock_guard<std::mutex> lock(m_abilityMutex);
    auto frame = std::make_shared<INodeAbility::FrameState>();
    if(!m_enabled)
    {
        return frame;
    }
    frame->stateBits = FLAT_STATE;
    osg::ref_ptr<osg::Uniform> matrix =
            new osg::Uniform(osg::Uniform::FLOAT_MAT4x2,"inVertex",10);
    osg::ref_ptr<osg::Uniform> count =
            new osg::Uniform(osg::Uniform::INT,"polySize");
    count->set(static_cast<int>(m_mapId2Hole.size()));
    int index = 0;
    for(const auto& one : m_mapId2Hole)
    {
        const FlatArea& area = one.second;
        osg::Matrix4x2 value;
        value.set(static_cast<float>(area.stLeftUp.dX),
                  static_cast<float>(area.stLeftUp.dY),
                  static_cast<float>(area.stRightUp.dX),
                  static_cast<float>(area.stRightUp.dY),
                  static_cast<float>(area.stRightDown.dX),
                  static_cast<float>(area.stRightDown.dY),
                  static_cast<float>(area.stLeftDown.dX),
                  static_cast<float>(area.stLeftDown.dY));
        matrix->setElement(index++,value);
    }
    frame->uniforms.push_back(matrix);
    frame->uniforms.push_back(count);
    return frame;
}

/// 增加洞
int CFlatAbility::AddHole(const FlatArea &flatArea)
{
    int index = 0;
    {
        std::lock_guard<std::mutex> lock(m_abilityMutex);
        if(m_mapId2Hole.size() >= 10)
        {
            return -1;
        }
        for(; index < 10; ++index)
        {
            if(m_mapId2Hole.find(index) == m_mapId2Hole.end())
            {
                m_mapId2Hole.emplace(index,flatArea);
                break;
            }
        }
    }
    AbilityStatusChanged();
    return index;
}

bool CFlatAbility::RemoveHole(int nIndex)
{
    {
        std::lock_guard<std::mutex> lock(m_abilityMutex);
        if(m_mapId2Hole.erase(nIndex) == 0)
        {
            return false;
        }
    }
    AbilityStatusChanged();
    return true;
}

#include <Math/VecMat.h>
#include <Math/YPRAngle.h>
#include <Math/Quaternion.h>
#include <SatelliteToolKit/SatelliteToolKit.h>
#include <Plot/Map/SpaceEnv/ISpaceBackGround.h>
#include <Plot/NodeCreate.h>
#include <ISceneCore.h>
#include <Inner/IRender.h>
#include <Inner/OsgExtern/OsgExtern.h>
#include "SpaceEnv.h"

CSpaceEnv::CSpaceEnv(ISceneGraph *pSceneGraph):
    ImplSceneGroup<ISpaceEnv>(pSceneGraph)
{
    m_vAllPos.resize(11);
}

CSpaceEnv::~CSpaceEnv()
{
    CSpaceEnv::PrepareForRemoval();
}

void CSpaceEnv::PrepareForRemoval()
{
    if(m_bRemovalPrepared)
    {
        return;
    }
    ImplSceneGroup<ISpaceEnv>::PrepareForRemoval();
    if(m_pSpaceBackGround != nullptr)
    {
        m_pSpaceBackGround->AsOsgSceneNode()->SetCanDelete(true);
        m_pSpaceBackGround = nullptr;
    }
    if(m_pMainCamera.valid())
    {
        m_pMainCamera->setClearMask(GL_DEPTH_BUFFER_BIT|GL_COLOR_BUFFER_BIT);
        m_pMainCamera = nullptr;
    }
}

/// 设置主相机
void CSpaceEnv::SetMainCamara(osg::Camera *pCamera)
{
    m_pMainCamera = pCamera;
    if(m_pMainCamera.valid())
    {
        m_pMainCamera->setClearMask(m_frameVisible && m_pSpaceBackGround != nullptr ? GL_DEPTH_BUFFER_BIT :
                                       GL_DEPTH_BUFFER_BIT|GL_COLOR_BUFFER_BIT);
    }
}

ISpaceBackGround *CSpaceEnv::GetSpaceBackGround()
{
    return(m_pSpaceBackGround);
}

/// 初始化节点
void CSpaceEnv::InitNode()
{
    std::string sErrorInfo;
    if(!InitSatelliteToolKit(GetExePath(),sErrorInfo))
    {
        osg::notify(osg::WARN)<<sErrorInfo<<std::endl;
    }

    m_pSpaceBackGround = PlotCreate::Node<ISpaceBackGround>(
        m_pSceneGraph->GetPlot(), "ISpaceBackGround");
    if (m_pSpaceBackGround != nullptr &&
        (m_pSpaceBackGround->AsOsgSceneNode() == nullptr ||
         m_pSpaceBackGround->AsOsgSceneNode()->GetRealNode() == nullptr))
    {
        m_pSpaceBackGround = nullptr;
    }

    ImplSceneGroup<ISpaceEnv>::InitNode();
    /// 判断是否加载成功
    if(m_pSpaceBackGround != nullptr && AddSceneNode(m_pSpaceBackGround))
    {
        m_pSpaceBackGround->AsOsgSceneNode()->SetCanDelete(false);
    }
    else
    {
        m_pSpaceBackGround = nullptr;
        if(m_pMainCamera.valid())
            m_pMainCamera->setClearMask(GL_DEPTH_BUFFER_BIT|GL_COLOR_BUFFER_BIT);
    }
}

#include <Satellite/TimeSys.h>
#include <Satellite/JPLEphemeris.h>
/// 更新时间
void CSpaceEnv::UpdateDate(double dMJD, const Math::CMatrix& rBackGroundMatrix, const Math::CMatrix &rCaleRote)
{
    Aerospace::CTimeSys timeSys(dMJD);
    double dMJDTT = timeSys.GetTT();

    m_vAllPos[10] = Aerospace::CJPLEphemeris::GetInstance()->GetPos(dMJDTT,Sun,Earth);
    if(rBackGroundMatrix)
    {
        m_vSun = m_vAllPos[10] * rBackGroundMatrix;
    }
    else
    {
        m_vSun = rCaleRote * m_vAllPos[10];
    }

    if(nullptr != m_pSpaceBackGround)
    {
        m_pSpaceBackGround->UpdateMatrix(rBackGroundMatrix);

        for(int nIndex=Mercury;nIndex<Sun;++nIndex)
        {
            if(nIndex != Earth)
            {
                m_vAllPos[nIndex-1] = Aerospace::CJPLEphemeris::GetInstance()
                        ->GetPos(dMJDTT,static_cast<PLANET_TYPE>(nIndex),Earth);
            }
        }

        m_pSpaceBackGround->UpdatePos(m_vAllPos);
    }
}

void CSpaceEnv::UpdateNodeFrame()
{
    ImplSceneGroup<ISpaceEnv>::UpdateNodeFrame();
    if(m_frameVisibleChanged && m_pMainCamera.valid())
    {
        m_pMainCamera->setClearMask(m_frameVisible && m_pSpaceBackGround != nullptr ? GL_DEPTH_BUFFER_BIT :
                                       GL_DEPTH_BUFFER_BIT|GL_COLOR_BUFFER_BIT);
    }
}

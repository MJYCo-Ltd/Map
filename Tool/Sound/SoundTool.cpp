#include "SoundTool.h"

CSoundTool::CSoundTool()
{

}

IToolBase *CreateTool(ISceneGraph *pSceneGraph, CToolSelector *pToolSelector,
                      const std::string &sInterfaceName)
{
    return(nullptr);
}

bool QueryInterface(std::string& sInterfaceName)
{
    sInterfaceName = "ISound";
    return(false);
}

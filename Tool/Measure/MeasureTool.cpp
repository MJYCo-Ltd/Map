#include "MeasureTool.h"

CMeasureTool::CMeasureTool()
{

}

IToolBase *CreateTool(ISceneGraph *pSceneGraph, CToolSelector *pToolSelector,
                      const std::string &sInterfaceName)
{
    return(nullptr);
}

bool QueryInterface(std::string& sInterfaceName)
{
    return(false);
}

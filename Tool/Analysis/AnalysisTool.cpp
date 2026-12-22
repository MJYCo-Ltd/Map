#include "AnalysisTool.h"

CAnalysisTool::CAnalysisTool()
{

}

IToolBase *CreateTool(ISceneGraph *pSceneGraph, CToolSelector *pToolSelector,
                      const std::string &sInterfaceName)
{
    return(nullptr);
}

bool QueryInterface(std::string& sInterfaceName)
{
    sInterfaceName = "IViewAnalysis";
    return(false);
}

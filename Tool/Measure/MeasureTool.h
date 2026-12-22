#ifndef CMEASURETOOL_H
#define CMEASURETOOL_H

#include <string>
#include <NoQt.h>
#include "../IToolBase.h"
class CMeasureTool
{
public:
    CMeasureTool();
};

extern "C"
{
    Q_DECL_EXPORT IToolBase* CreateTool(ISceneGraph* pSceneGraph,
                                      CToolSelector* pToolSelector,
                                      const std::string& sInterfaceName);
    Q_DECL_EXPORT bool QueryInterface(std::string& sInterfaceName);
};
#endif // CMEASURETOOL_H

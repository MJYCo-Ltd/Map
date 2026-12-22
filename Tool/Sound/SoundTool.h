#ifndef CSOUNDTOOL_H
#define CSOUNDTOOL_H

#include <string>
#include <NoQt.h>
#include "../IToolBase.h"
class CSoundTool
{
public:
    CSoundTool();
};

extern "C"
{
    Q_DECL_EXPORT IToolBase* CreateTool(ISceneGraph* pSceneGraph,
                                      CToolSelector* pToolSelector,
                                      const std::string& sInterfaceName);
    Q_DECL_EXPORT bool QueryInterface(std::string& sInterfaceName);
};
#endif // CSOUNDTOOL_H

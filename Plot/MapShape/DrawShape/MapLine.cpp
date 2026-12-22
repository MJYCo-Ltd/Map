#include "MapLine.h"

bool CMapLine::PrepareDependencies()
{
    return PrepareGeometryDependencies("ILine",m_pDrawLine);
}
void CMapLine::Update()
{
    RequestMapUpdate(GetLifetime());
}

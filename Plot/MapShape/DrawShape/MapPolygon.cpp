#include "MapPolygon.h"

bool CMapPolygon::PrepareDependencies()
{
    return PrepareGeometryDependencies("IPolygon",m_pDrawPolygon);
}

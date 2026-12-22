#include "MapPolygon3D.h"

bool CMapPolygon3D::PrepareDependencies()
{
    return PrepareGeometryDependencies("IPolygon3D",m_pDrawPolygon);
}

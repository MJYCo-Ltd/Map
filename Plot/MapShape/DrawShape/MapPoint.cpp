#include "MapPoint.h"

bool CMapPoint::PrepareDependencies()
{
    return PrepareGeometryDependencies("IPoint",m_pDrawPoint);
}
